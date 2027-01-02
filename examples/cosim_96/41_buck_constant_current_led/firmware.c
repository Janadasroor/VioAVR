/*
 * Closed-Loop Buck Constant-Current High-Power LED Driver (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 41
 *
 * Outputs:
 *   - PB1 (OC1A, do9): Timer1 62.5 kHz Fast PWM (Mode 14, TOP = ICR1 = 255)
 *   - PB3 (do11):      Control-loop heartbeat
 * Inputs:
 *   - ADC0 (PC0):      1.0 ohm LED current-sense shunt (1.0 V/A; 0.35 V = 350 mA)
 *   - ADC1 (PC1):      Dimming setpoint (0.35 V -> 350 mA, 0.70 V -> 700 mA)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP     255U    /* 16 MHz / (1 * 256) = 62.5 kHz Fast PWM */
#define MIN_DUTY    0U
#define MAX_DUTY    230U    /* ~90% max duty cycle */
#define INIT_DUTY   130L    /* Feedforward near 6.4 V / 12 V */

/* Q8 fixed-point PI gains */
#define PI_SCALE    256L
#define PI_SHIFT    8
#define KP_GAIN     24L     /* Proportional gain (Q8) */
#define KI_GAIN     6L      /* Integral gain (Q8) per loop sample */
#define INTEG_MIN   ((int32_t)MIN_DUTY * PI_SCALE)
#define INTEG_MAX   ((int32_t)MAX_DUTY * PI_SCALE)

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB1 (OC1A PWM), PB3 (heartbeat) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB3));
    PORTB = 0U;

    /* Timer1: Mode 14 (Fast PWM, TOP = ICR1 = 255), prescaler = 1 -> 62.5 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = (uint16_t)INIT_DUTY;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    int32_t pi_integ = INIT_DUTY * PI_SCALE;
    hw_init();

    for (;;) {
        uint16_t i_adc   = adc_read(0U);
        uint16_t dim_adc = adc_read(1U);
        int32_t  err     = (int32_t)dim_adc - (int32_t)i_adc;

        int32_t new_integ = pi_integ + (err * KI_GAIN);
        if (new_integ < INTEG_MIN) {
            new_integ = INTEG_MIN;
        } else if (new_integ > INTEG_MAX) {
            new_integ = INTEG_MAX;
        }

        int32_t duty = ((err * KP_GAIN) + new_integ) >> PI_SHIFT;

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
