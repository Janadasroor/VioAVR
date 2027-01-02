/*
 * Brushed DC Motor H-Bridge Speed Controller with Tachometer PI (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 17
 *
 * Outputs:
 *   - PB1 (OC1A, do9):  20 kHz forward PWM (Timer1 Mode 10, TOP = ICR1 = 400)
 *   - PB2 (OC1B, do10): reverse/brake leg (held LOW for unipolar forward drive)
 *   - PB3 (do11):       control-loop heartbeat
 * Input:
 *   - ADC0 (PC0):       tachometer voltage (V_tach = omega / 100, 2.50 V = 250 rad/s)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP      400U   /* 16 MHz / (2 * 400) = 20 kHz phase-correct PWM */
#define MIN_DUTY     0U
#define MAX_DUTY     380U   /* 95% max duty cycle */
#define SPEED_REF    512L   /* 2.50 V tach -> 250 rad/s */

/* Q8 fixed-point PI gains */
#define PI_SCALE     256L
#define PI_SHIFT     8
#define KP_GAIN      192L   /* 0.75 duty/ADC count */
#define KI_GAIN      1L     /* 1/256 duty/ADC count per sample */
#define INTEG_MIN    ((int32_t)MIN_DUTY * PI_SCALE)
#define INTEG_MAX    ((int32_t)MAX_DUTY * PI_SCALE)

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

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1), prescaler = 1 -> 20 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    OCR1B  = 0U;

    /* Non-inverting OC1A (forward PWM); OC1B disconnected and held LOW */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    int32_t pi_integ = 0L;
    hw_init();

    for (;;) {
        uint16_t v_adc = adc_read_ch0();
        int32_t  err   = SPEED_REF - (int32_t)v_adc;

        int32_t p_term    = err * KP_GAIN;
        int32_t new_integ = pi_integ + (err * KI_GAIN);
        if (new_integ < INTEG_MIN) {
            new_integ = INTEG_MIN;
        } else if (new_integ > INTEG_MAX) {
            new_integ = INTEG_MAX;
        }

        int32_t duty = (p_term + new_integ) >> PI_SHIFT;

        /* Conditional anti-windup */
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
        PINB  = (uint8_t)(1U << PB3); /* Heartbeat */
    }
}
