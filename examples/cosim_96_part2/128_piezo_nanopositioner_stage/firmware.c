/*
 * High-Voltage Piezo Nanopositioner Stage (0-60V Boost Driver + Strain-Gauge Feedback)
 * VioAVR + VioMATRIXC Co-Simulation Example 128 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 Phase-Correct PWM (Mode 10, TOP = ICR1 = 200 -> 40 kHz) on PB1 (OC1A, SW_CHG)
 *   - Controlled bleed MOSFET driver on PB2 (SW_DIS) for active overshoot discharge
 *   - Strain-gauge divider feedback (V_piezo / 15) on ADC0 (PC0, channel=16)
 *   - Target displacement command (same /15 scale) on ADC1 (PC1, channel=17):
 *       2.00 V (0..8 ms)  -> 30.0 V piezo
 *       3.33 V (8..16 ms) -> 50.0 V piezo
 *   - Q10 fixed-point PI voltage controller with conditional-integration anti-windup
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP       200U  /* 16 MHz / (2 * 200) = 40 kHz phase-correct PWM */
#define MIN_DUTY      0U
#define MAX_DUTY      140U  /* 70% max duty clamp for fast ramp to 50V-60V */

/* Active bleed deadband: engage SW_DIS if V_piezo exceeds target by > ~1.5 V */
#define BLEED_THRESH  (-20L)

/* Q10 fixed-point PI gains tuned for 220uH / 2.2uF DCM boost into capacitive piezo */
#define PI_SCALE      1024L
#define PI_SHIFT      10
#define KP_GAIN       768L
#define KI_GAIN       18L
#define INTEG_MIN     0L
#define INTEG_MAX     ((int32_t)MAX_DUTY * PI_SCALE)

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB1 (OC1A, SW_CHG) and PB2 (SW_DIS bleed MOSFET) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB2));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1 = 200), non-inverting OC1A, prescaler = 1 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/conversion) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    int32_t pi_integ = 0L;
    hw_init();

    for (;;) {
        uint16_t fb_adc  = adc_read(0U);
        uint16_t cmd_adc = adc_read(1U);

        int32_t err = (int32_t)cmd_adc - (int32_t)fb_adc;

        /* Active bleed when piezo voltage overshoots target beyond deadband */
        if (err < BLEED_THRESH) {
            OCR1A = 0U;
            PORTB |= (uint8_t)(1U << PB2);
            pi_integ += err * (KI_GAIN >> 1);
            if (pi_integ < INTEG_MIN) {
                pi_integ = INTEG_MIN;
            }
            continue;
        }
        PORTB &= (uint8_t)~(1U << PB2);

        /* PI voltage-mode control with conditional integration anti-windup */
        int32_t p_term    = err * KP_GAIN;
        int32_t new_integ = pi_integ + (err * KI_GAIN);
        if (new_integ < INTEG_MIN) {
            new_integ = INTEG_MIN;
        } else if (new_integ > INTEG_MAX) {
            new_integ = INTEG_MAX;
        }

        int32_t u_q  = p_term + new_integ;
        int32_t duty = u_q >> PI_SHIFT;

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

        OCR1A = (uint16_t)duty;
    }
}
