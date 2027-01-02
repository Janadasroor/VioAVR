/*
 * Closed-Loop PID Soldering Iron Heater Controller (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 49
 *
 * Outputs:
 *   - PB1 (OC1A, do9): Timer1 20 kHz phase-correct PWM (TOP = ICR1 = 400)
 *   - PB3 (do11):      Control-loop heartbeat
 * Input:
 *   - ADC0 (PC0):      K-type thermocouple amplifier (10 mV/degC -> 3.50 V @ 350 degC)
 *                      Target: 350 degC = 3.50 V = 717 ADC counts (@ AVcc = 5.0 V)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP     400U    /* 16 MHz / (2 * 400) = 20 kHz phase-correct PWM */
#define MIN_DUTY    0U
#define MAX_DUTY    400U    /* 100% max heater duty */
#define TEMP_REF    717L    /* 3.50 V = 350 degC */

/* Q8 fixed-point PID gains */
#define PI_SCALE    256L
#define PI_SHIFT    8
#define KP_GAIN     256L    /* 1.00 duty/count */
#define KI_GAIN     2L      /* 2/256 duty/count per sample */
#define KD_GAIN     512L    /* 2.00 duty/delta-count */
#define INTEG_MIN   ((int32_t)MIN_DUTY * PI_SCALE)
#define INTEG_MAX   ((int32_t)MAX_DUTY * PI_SCALE)

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB1 (OC1A PWM), PB3 (heartbeat) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB3));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1), prescaler = 1 -> 20 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    int32_t integ    = 0L;
    int32_t prev_err = 0L;
    hw_init();

    for (;;) {
        uint16_t v_adc = adc_read_ch0();
        int32_t  err   = TEMP_REF - (int32_t)v_adc;
        int32_t  deriv = err - prev_err;
        prev_err = err;

        int32_t new_integ = integ + (err * KI_GAIN);
        if (new_integ < INTEG_MIN) {
            new_integ = INTEG_MIN;
        } else if (new_integ > INTEG_MAX) {
            new_integ = INTEG_MAX;
        }

        int32_t p_term = err * KP_GAIN;
        int32_t d_term = deriv * KD_GAIN;
        int32_t duty   = (p_term + new_integ + d_term) >> PI_SHIFT;

        /* Conditional anti-windup */
        uint8_t sat_high = (duty > (int32_t)MAX_DUTY) && (err > 0);
        uint8_t sat_low  = (duty < (int32_t)MIN_DUTY) && (err < 0);
        if (!sat_high && !sat_low) {
            integ = new_integ;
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
