/*
 * 24V -> 5.0V Synchronous Buck Converter Controller (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 01
 *
 * Features:
 *   - Timer1 complementary phase-correct PWM (Mode 10, TOP = ICR1 = 200 -> 40 kHz)
 *     on PB1 (OC1A, high-side) and PB2 (OC1B, low-side) with 500 ns dead-time
 *   - ADC0 (PC0) feedback sampling Vout / 2 (AVcc = 5.0 V reference)
 *   - Soft-start voltage ramp (0 -> 5.0 V over ~1.6 ms)
 *   - Fixed-point Q8 PI voltage-mode regulation with anti-windup
 *   - Control-loop heartbeat toggle on PB3
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP      200U   /* 16 MHz / (2 * 200) = 40 kHz phase-correct PWM */
#define DEADTIME     8U     /* 8 ticks = 500 ns dead-time per edge */
#define MIN_DUTY     2U     /* 1.0% minimum active duty */
#define MAX_DUTY     140U   /* 70.0% maximum duty clamp */
#define VREF_FINAL   512U   /* 2.50 V at ADC0 -> 5.00 V Vout (10k/10k divider) */
#define SOFT_STEP    12U    /* +12 ADC counts per 25 us -> 512 in ~1.07 ms */

/* Q10 fixed-point PI gains (tuned for ~35 kHz ADC0 loop on 100uH/100uF buck) */
#define PI_SCALE     1024L
#define PI_SHIFT     10
#define KP_GAIN      16L    /* Proportional gain (Q10 = 1/64 duty/count) */
#define KI_GAIN      3L     /* Integral gain (Q10) per loop sample */
#define INTEG_MIN    ((int32_t)MIN_DUTY * PI_SCALE)
#define INTEG_MAX    ((int32_t)MAX_DUTY * PI_SCALE)

static volatile uint16_t soft_target = 0U;
static volatile uint8_t  duty_cmd    = MIN_DUTY;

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

/* 40 kHz Timer1 BOTTOM overflow ISR: soft-start reference ramp */
ISR(TIMER1_OVF_vect) {
    if (soft_target < VREF_FINAL) {
        uint16_t next = soft_target + SOFT_STEP;
        soft_target = (next > VREF_FINAL) ? VREF_FINAL : next;
    }
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB1 (OC1A), PB2 (OC1B), PB3 (heartbeat) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB2) | (1U << PB3));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1), prescaler = 1 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = MIN_DUTY;
    OCR1B  = (uint16_t)MIN_DUTY + DEADTIME;
    duty_cmd = MIN_DUTY;

    /* Non-inverting OC1A (high-side), inverting OC1B (low-side) */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));
    TIMSK1 = (uint8_t)(1U << TOIE1);

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    int32_t pi_integ = INTEG_MIN;
    hw_init();
    sei();

    for (;;) {
        uint16_t v_adc = adc_read_ch0();

        cli();
        uint16_t target = soft_target;
        sei();

        int32_t err = (int32_t)target - (int32_t)v_adc;

        /* Provisional PI output with anti-windup clamping */
        int32_t p_term    = err * KP_GAIN;
        int32_t new_integ = pi_integ + (err * KI_GAIN);
        if (new_integ < INTEG_MIN) {
            new_integ = INTEG_MIN;
        } else if (new_integ > INTEG_MAX) {
            new_integ = INTEG_MAX;
        }

        int32_t u_q = p_term + new_integ;
        int32_t duty = u_q >> PI_SHIFT;

        /* Conditional integration: freeze integrator when output is saturated in error direction */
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

        /* Control-loop heartbeat on PB3 */
        PINB = (uint8_t)(1U << PB3);
    }
}
