#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Pulse-Reverse Electroplating Bath Current Controller
 * (4 ms Forward Deposition @ +1.5 A / 1 ms Reverse De-Plate @ -1.0 A)
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 255): 62.5 kHz H-bridge PWM
 *     PB1 (OC1A / do9)  : FWD (positive bath current)
 *     PB2 (OC1B / do10) : REV (negative bath current)
 * - PB0 (do8)           : REV_PULSE indicator (HIGH during 1 ms reverse pulse)
 * - Timer0 (prescaler 1024 -> 15.625 kHz, 64 us/tick): exact 4 ms / 1 ms timing
 * - ADC0 (PC0, ch 16)   : bidirectional current sense (2.5 V + 0.5 * I_bath)
 *     +1.5 A -> 3.25 V -> 666 counts
 *     -1.0 A -> 2.00 V -> 410 counts
 */

#define PWM_TOP         255U
#define FWD_TICKS       63U     /* 63 * 64 us = 4.032 ms */
#define CYCLE_TICKS     79U     /* 79 * 64 us = 5.056 ms (rev = 1.024 ms) */

#define TARGET_FWD_ADC  666     /* +1.5 A */
#define TARGET_REV_ADC  410     /* -1.0 A */

#define KP_Q8           64
#define KI_Q8           12
#define I_MIN           0L
#define I_MAX           ((int32_t)PWM_TOP << 8)

static void gpio_init(void) {
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2);
    PORTB &= ~(1 << PB0);
}

static void pwm_init(void) {
    ICR1 = PWM_TOP;
    OCR1A = 144;    /* nominal +1.5 A duty (~56%) */
    OCR1B = 0;
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void timer0_init(void) {
    TCCR0A = 0;
    TCCR0B = (1 << CS02) | (1 << CS00);    /* prescaler 1024 -> 64 us/tick */
    TCNT0 = 0;
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/sample) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

static uint16_t pi_update(int32_t error, int32_t *integ) {
    int32_t p_term = KP_Q8 * error;
    int32_t next_integ = *integ + (KI_Q8 * error);
    if (next_integ > I_MAX) {
        next_integ = I_MAX;
    } else if (next_integ < I_MIN) {
        next_integ = I_MIN;
    }

    int32_t duty = (p_term + next_integ) >> 8;
    if (duty > (int32_t)PWM_TOP) {
        duty = (int32_t)PWM_TOP;
        if (error < 0) {
            *integ = next_integ;
        }
    } else if (duty < 0) {
        duty = 0;
        if (error > 0) {
            *integ = next_integ;
        }
    } else {
        *integ = next_integ;
    }
    return (uint16_t)duty;
}

int main(void) {
    gpio_init();
    pwm_init();
    timer0_init();
    adc_init();

    int32_t integ_fwd = 144L << 8;
    int32_t integ_rev = 96L << 8;

    while (1) {
        if (TCNT0 >= CYCLE_TICKS) {
            TCNT0 -= CYCLE_TICKS;
        }

        int32_t sample = (int32_t)adc_read();

        if (TCNT0 < FWD_TICKS) {
            /* Forward deposition pulse: +1.5 A */
            PORTB &= ~(1 << PB0);   /* REV_PULSE = LOW */
            OCR1B = 0;
            OCR1A = pi_update(TARGET_FWD_ADC - sample, &integ_fwd);
        } else {
            /* Reverse stripping pulse: -1.0 A */
            PORTB |= (1 << PB0);    /* REV_PULSE = HIGH */
            OCR1A = 0;
            OCR1B = pi_update(sample - TARGET_REV_ADC, &integ_rev);
        }
    }

    return 0;
}
