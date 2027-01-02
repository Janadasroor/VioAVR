/*
 * High-Efficiency Synchronous Boost Converter (12V -> 24V, 1.0A)
 * VioAVR + VioMATRIXC Co-Simulation Example 103 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 Mode 10 phase-correct PWM (TOP = ICR1 = 400 -> 20 kHz, 50 us period)
 *   - Complementary gate drive with 1.0 us dead-time (16 ticks @ 16 MHz):
 *       PB1 (OC1A, non-inverting) -> Low-side main MOSFET (SW_LS)
 *       PB2 (OC1B, inverting)     -> High-side synchronous rectifier (SW_HS)
 *   - Atomic non-overlapping OCR1A/OCR1B update prevents shoot-through
 *   - ADC0 (PC0) feedback sampling Vout / 8 (AVcc = 5.0V -> 24V = 3.0V = 614)
 *   - Fixed-point Q10 PI voltage-mode regulation with anti-windup
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP         400U    /* 16 MHz / (2 * 400) = 20 kHz phase-correct PWM */
#define DEADTIME        16U     /* 16 ticks = 1.0 us dead-time per edge */
#define MIN_DUTY        120U    /* 30.0% minimum active duty (limits reverse current) */
#define MAX_DUTY        260U    /* 65.0% maximum duty clamp (leaves dead-time margin) */

/*
 * Feedback divider: 70k / 10k -> Vfb = Vout / 8.
 * With AVcc = 5.0 V, 10-bit ADC:
 *   12.0 V -> 1.50 V -> 307 counts
 *   24.0 V -> 3.00 V -> 614 counts
 */
#define VREF_FINAL      614U

/* Q10 fixed-point PI gains (scaled by 1024, tuned for 20 kHz sync boost) */
#define PI_SCALE        1024L
#define PI_SHIFT        10
#define KP_Q10          24L     /* ~0.023 duty counts / ADC LSB */
#define KI_Q10          2L      /* ~0.0020 duty counts / (ADC LSB * sample) */
#define INTEG_MIN       ((int32_t)MIN_DUTY * PI_SCALE)
#define INTEG_MAX       ((int32_t)MAX_DUTY * PI_SCALE)

static uint16_t duty_cmd = 200U;

static inline void pwm_set_duty_atomic(uint16_t new_duty) {
    if (new_duty < MIN_DUTY) {
        new_duty = MIN_DUTY;
    } else if (new_duty > MAX_DUTY) {
        new_duty = MAX_DUTY;
    }
    uint16_t ocr_b = new_duty + DEADTIME;
    if (ocr_b > PWM_TOP) {
        ocr_b = PWM_TOP;
    }

    /* Non-overlapping update order prevents shoot-through across 16-bit writes */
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

static void hw_init(void) {
    /* PB1 (OC1A, SW_LS) and PB2 (OC1B, SW_HS) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB2));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1), prescaler = 1 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    /* Start at ideal 12V -> 24V boost duty ratio: D = 0.50 (200 / 400) */
    OCR1A  = 200U;
    OCR1B  = 200U + DEADTIME;
    duty_cmd = 200U;

    /* Non-inverting OC1A (SW_LS), inverting OC1B (SW_HS) */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));

    /* ADC0 (PC0): AVcc reference, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    /* Seed integrator at D = 0.50 (200 / 400) for fast, low-overshoot settling */
    int32_t pi_integ = (int32_t)200 * PI_SCALE;

    hw_init();

    for (;;) {
        uint16_t v_adc = adc_read_ch0();
        int32_t err = (int32_t)VREF_FINAL - (int32_t)v_adc;

        /* Provisional PI calculation with conditional-integration anti-windup */
        int32_t p_term = err * KP_Q10;
        int32_t new_integ = pi_integ + (err * KI_Q10);
        if (new_integ < INTEG_MIN) {
            new_integ = INTEG_MIN;
        } else if (new_integ > INTEG_MAX) {
            new_integ = INTEG_MAX;
        }

        int32_t duty = (p_term + new_integ) >> PI_SHIFT;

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

        pwm_set_duty_atomic((uint16_t)duty);
    }

    return 0;
}
