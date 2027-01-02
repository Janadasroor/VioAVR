#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Proportional Hydraulic Valve Current Controller with Anti-Stiction Dither
 * ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 639 -> 25 kHz, 40 us/tick) on PB1 (OC1A, do9)
 * - ADC0 (PC0, ch16): Valve current sense across 1 ohm shunt (1.0 V/A)
 * - ADC1 (PC1, ch17): Command setpoint voltage (0.75 V -> 0.75 A nominal)
 * - 500 Hz (25 ticks/half-cycle) +/-10% square dither superimposed on setpoint
 */

#define PWM_TOP          639
#define DUTY_MIN         32
#define DUTY_MAX         608
#define DUTY_INIT        320    /* 50% initial duty for rapid convergence */
#define DITHER_HALF_CYC  25U    /* 25 * 40 us = 1.0 ms -> exact 500 Hz */

static volatile uint8_t dither_cnt  = 0;
static volatile uint8_t dither_high = 0;

ISR(TIMER1_OVF_vect) {
    dither_cnt++;
    if (dither_cnt >= DITHER_HALF_CYC) {
        dither_cnt = 0;
        dither_high ^= 1U;
    }
}

static void hw_init(void) {
    DDRB |= (1 << PB1);
    TCCR1A = 0;
    TCCR1B = 0;
    TCNT1  = 0;

    ICR1  = PWM_TOP;
    OCR1A = DUTY_INIT;

    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13)  | (1 << WGM12) | (1 << CS10);
    TIMSK1 = (1 << TOIE1);

    /* AVcc reference (5.0V), prescaler 32 -> 500 kHz ADC clock */
    ADMUX  = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read_ch(uint8_t ch) {
    ADMUX = (uint8_t)((1 << REFS0) | (ch & 0x07U));
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    hw_init();
    sei();

    int32_t integ = (int32_t)DUTY_INIT << 8;
    const int32_t i_min = (int32_t)DUTY_MIN << 8;
    const int32_t i_max = (int32_t)DUTY_MAX << 8;

    while (1) {
        int32_t i_meas = (int32_t)adc_read_ch(0);
        int32_t i_cmd  = (int32_t)adc_read_ch(1);

        /* Superimpose +/-10% 500 Hz anti-stiction dither onto current setpoint */
        int32_t dither = i_cmd / 10;
        cli();
        uint8_t hi = dither_high;
        sei();
        int32_t target = hi ? (i_cmd + dither) : (i_cmd - dither);

        int32_t err = target - i_meas;

        /* Crisp PI loop (Q8 integrator) so coil tracks 500 Hz dither */
        int32_t p_term = err * 2560L;   /* 10.0 counts/LSB */
        int32_t next_i = integ + (err * 96L);

        if (next_i > i_max) {
            next_i = i_max;
        } else if (next_i < i_min) {
            next_i = i_min;
        }

        int32_t duty = (p_term + next_i) >> 8;
        if (duty > DUTY_MAX) {
            duty = DUTY_MAX;
            if (err < 0) {
                integ = next_i;
            }
        } else if (duty < DUTY_MIN) {
            duty = DUTY_MIN;
            if (err > 0) {
                integ = next_i;
            }
        } else {
            integ = next_i;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
