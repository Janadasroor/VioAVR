/*
 * Bidirectional DC Microgrid Half-Bridge Converter (24V Bus <-> 12V Battery)
 * VioAVR + VioMATRIXC Co-Simulation Example 104 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 complementary phase-correct PWM (Mode 10, TOP = ICR1 = 200 -> 40 kHz)
 *     on PB1 (OC1A, SW_HS) and PB2 (OC1B, SW_LS) with 375 ns dead-time
 *   - ADC0 (PC0) feedback sampling Vbus / 8 (AVcc = 5.0 V reference)
 *   - Mode 0 (Grid-Connected, 0..5 ms): Regulated buck-charge into 12V battery (I_bat > 0)
 *   - Mode 1 (Islanded Backup, >=5 ms): Automatic transition on Vbus drop (<21.5 V)
 *     to closed-loop boost regulation holding the 24V microgrid bus at 24.0 V (I_bat < 0)
 *   - Mode status output on PB3 (LOW = buck-charge, HIGH = backup boost)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP       200U  /* 16 MHz / (2 * 200) = 40 kHz phase-correct PWM */
#define DEADTIME      6U    /* 6 ticks = 375 ns dead-time per edge */
#define MIN_DUTY      50U   /* 25.0% minimum high-side duty (max boost ~4x) */
#define MAX_DUTY      150U  /* 75.0% maximum high-side duty */

/* Buck-charge target duty when 24V source is present:
 * At Vbus ~ 23.0 V, D = 107/200 (0.535) gives Vsw_avg ~ 12.3 V -> I_bat > 0 */
#define BUCK_CHG_DUTY 107U

/* ADC0 thresholds for 70k/10k divider (Vbus / 8, AVcc = 5.0 V):
 * 1 count = 5.0 * 8 / 1024 = 39.0625 mV */
#define VBUS_REF_ADC  614U  /* 24.0 V -> 3.00 V -> 614 counts */
#define VBUS_UV_TRIP  550U  /* 21.5 V -> 2.69 V -> 550 counts */

/* Q10 fixed-point PI gains for Boost Mode voltage regulation (err = Vbus - Vref)
 * Increasing D lowers Vbus (more buck); decreasing D raises Vbus (more boost). */
#define PI_SCALE      1024L
#define PI_SHIFT      10
#define KP_GAIN       384L
#define KI_GAIN       4L
#define INTEG_MIN     ((int32_t)MIN_DUTY * PI_SCALE)
#define INTEG_MAX     ((int32_t)MAX_DUTY * PI_SCALE)

static volatile uint8_t duty_cmd = BUCK_CHG_DUTY;

static inline void pwm_set_duty_atomic(uint8_t new_duty) {
    if (new_duty < MIN_DUTY) {
        new_duty = MIN_DUTY;
    } else if (new_duty > MAX_DUTY) {
        new_duty = MAX_DUTY;
    }
    uint16_t ocr_b = (uint16_t)new_duty + DEADTIME;
    if (ocr_b > PWM_TOP) {
        ocr_b = PWM_TOP;
    }
    /* Safe non-overlapping update order prevents shoot-through across 16-bit writes */
    cli();
    if (new_duty > duty_cmd) {
        OCR1B = ocr_b;
        OCR1A = new_duty;
    } else {
        OCR1A = new_duty;
        OCR1B = ocr_b;
    }
    duty_cmd = new_duty;
    sei();
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB1 (OC1A, SW_HS), PB2 (OC1B, SW_LS), PB3 (mode indicator) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB2) | (1U << PB3));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1), prescaler = 1 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = BUCK_CHG_DUTY;
    OCR1B  = (uint16_t)BUCK_CHG_DUTY + DEADTIME;
    duty_cmd = BUCK_CHG_DUTY;

    /* Non-inverting OC1A (high-side), inverting OC1B (low-side) */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    uint8_t boost_mode = 0U;
    int32_t pi_integ = (int32_t)BUCK_CHG_DUTY * PI_SCALE;
    uint8_t uv_count = 0U;

    hw_init();

    for (;;) {
        uint16_t v_adc = adc_read_ch0();

        if (!boost_mode) {
            /* Grid-connected buck-charging mode: keep steady charge duty into 12V battery */
            if (v_adc < VBUS_UV_TRIP) {
                if (++uv_count >= 2U) {
                    boost_mode = 1U;
                    pi_integ = (int32_t)96U * PI_SCALE; /* Seed near ~0.48 boost duty */
                    PORTB |= (uint8_t)(1U << PB3);
                }
            } else {
                uv_count = 0U;
                pwm_set_duty_atomic(BUCK_CHG_DUTY);
            }
        } else {
            /* Islanded backup boost mode: regulate Vbus to 24.0 V using battery energy */
            int32_t err = (int32_t)v_adc - (int32_t)VBUS_REF_ADC;

            int32_t p_term    = err * KP_GAIN;
            int32_t new_integ = pi_integ + (err * KI_GAIN);
            if (new_integ < INTEG_MIN) {
                new_integ = INTEG_MIN;
            } else if (new_integ > INTEG_MAX) {
                new_integ = INTEG_MAX;
            }

            int32_t u_q  = p_term + new_integ;
            int32_t duty = u_q >> PI_SHIFT;

            /* Conditional integration anti-windup */
            uint8_t sat_high = (duty > (int32_t)MAX_DUTY) && (err > 0);
            uint8_t sat_low  = (duty < (int32_t)MIN_DUTY) && (err < 0);
            if (!sat_high && !sat_low) {
                pi_integ = new_integ;
            }

            if (duty < (int32_t)MIN_DUTY) {
                duty = (int32_t)MIN_DUTY;
            } else if (duty > (int32_t)MAX_DUTY) {
                duty = (int32_t)MAX_DUTY;
            }

            pwm_set_duty_atomic((uint8_t)duty);
        }
    }
}
