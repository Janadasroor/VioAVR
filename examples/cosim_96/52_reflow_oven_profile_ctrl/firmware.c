#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * SMD Solder Reflow Oven Multi-Stage Profile Controller
 * ATmega328P @ 16 MHz, time-compressed 16 ms profile
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 639 -> 25 kHz, 40 us/tick) on PB1 (OC1A, do9)
 * - Cooling fan output on PB0 (do8)
 * - ADC0 (PC0, ch16): thermocouple 0..3.0 V = 0..300 C (1.0 V = 100 C = ~205 counts)
 * - Stages:
 *     0..4 ms   (tick   0.. 99): Preheat ramp  25 C -> 150 C (51 -> 307)
 *     4..8 ms   (tick 100..199): Soak ramp    150 C -> 180 C (307 -> 369)
 *     8..12 ms  (tick 200..299): Reflow peak  245 C (502)
 *    12..16 ms  (tick 300..   ): Cool-down    heater OFF, fan ON
 */

#define PWM_TOP   639U

static volatile uint16_t tick_40us = 0;

ISR(TIMER1_OVF_vect) {
    tick_40us++;
}

static void hw_init(void) {
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= (uint8_t)~(1 << PB0); /* Fan OFF initially */

    TCCR1A = 0;
    TCCR1B = 0;
    TCNT1  = 0;
    ICR1   = PWM_TOP;
    OCR1A  = 0;

    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13)  | (1 << WGM12) | (1 << CS10);
    TIMSK1 = (1 << TOIE1);

    /* AVcc reference (5.0V), ADC0 (PC0), prescaler 32 -> 500 kHz ADC clock */
    ADMUX  = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static int32_t profile_target(uint16_t t, uint8_t *fan_on) {
    if (t < 100U) {
        *fan_on = 0;
        /* Linear ramp 51 -> 307 over 100 ticks */
        return (int32_t)(51U + (((uint32_t)t * 256U) / 100U));
    } else if (t < 200U) {
        *fan_on = 0;
        /* Linear ramp 307 -> 369 over 100 ticks */
        uint16_t dt = (uint16_t)(t - 100U);
        return (int32_t)(307U + (((uint32_t)dt * 62U) / 100U));
    } else if (t < 300U) {
        *fan_on = 0;
        /* Reflow peak: 245 C -> 502 counts */
        return 502L;
    } else {
        *fan_on = 1;
        return 51L;
    }
}

int main(void) {
    hw_init();
    sei();

    int32_t integ = 0;
    const int32_t i_max = (int32_t)PWM_TOP << 8;

    while (1) {
        cli();
        uint16_t t = tick_40us;
        sei();

        uint8_t fan_on = 0;
        int32_t target = profile_target(t, &fan_on);
        int32_t sample = (int32_t)adc_read();

        if (fan_on) {
            PORTB |= (1 << PB0);
            OCR1A = 0;
            integ = 0;
            continue;
        }

        PORTB &= (uint8_t)~(1 << PB0);

        int32_t error = target - sample;
        int32_t p_term = error * 1600L;       /* ~6.25 counts/LSB in Q8 */
        int32_t next_i = integ + (error * 64L);

        if (next_i > i_max) {
            next_i = i_max;
        } else if (next_i < 0) {
            next_i = 0;
        }

        int32_t duty = (p_term + next_i) >> 8;
        if (duty > (int32_t)PWM_TOP) {
            duty = (int32_t)PWM_TOP;
            if (error < 0) {
                integ = next_i;
            }
        } else if (duty < 0) {
            duty = 0;
            if (error > 0) {
                integ = next_i;
            }
        } else {
            integ = next_i;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
