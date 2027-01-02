/*
 * Smart Biometric Door Deadbolt Solenoid Driver (Jam-Current Protection + Auto-Relock)
 * VioAVR + VioMATRIXC Co-Simulation Example 136 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Digital unlock trigger on PD2 (di26)
 *   - Timer1 Phase-Correct PWM (Mode 10, TOP = ICR1 = 200, prescaler = 8 -> 5.0 kHz)
 *     on PB1 (OC1A, do9) driving low-side MOSFET + 12V deadbolt coil (4 mH, 6 ohm)
 *   - State machine (exact 200 us Timer1 overflow tick):
 *       IDLE   (0..2 ms):   Coil OFF (0%), UNLOCKED (PB0/do8) = LOW
 *       PULL   (2..5 ms):   100% pull-in pulse (15 ticks = 3.0 ms)
 *       HOLD   (5..12 ms):  35% hold PWM (35 ticks = 7.0 ms), UNLOCKED (PB0/do8) = HIGH
 *       RELOCK (>=12 ms):   Auto-relock, coil OFF (0%), UNLOCKED = LOW
 *   - Continuous coil current monitoring on ADC0 (PC0, 0.5 ohm shunt x 4 = 2.0 V/A)
 *     with jam overcurrent shutdown (> 2.15 A -> ADC0 >= 880)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP       200U  /* 16 MHz / (8 * 2 * 200) = 5.0 kHz (200 us period) */
#define DUTY_OFF      0U
#define DUTY_HOLD     70U   /* 35% hold duty */
#define DUTY_PULL     200U  /* 100% pull-in duty */

#define PULL_TICKS    15U   /* 15 * 200 us = 3.0 ms pull-in (2..5 ms) */
#define HOLD_TICKS    35U   /* 35 * 200 us = 7.0 ms hold (5..12 ms) */

/* Jam overcurrent limit: 2.15 A * 0.5 ohm * 4 = 4.30 V -> 880 ADC counts
 * Normal 100% pull-in steady current is ~1.83 A (~750 counts). */
#define JAM_ADC_TH    880U
#define JAM_FILTER_N  3U

#define ST_IDLE       0U
#define ST_PULL       1U
#define ST_HOLD       2U
#define ST_LOCKED     3U
#define ST_FAULT      4U

static volatile uint8_t  state      = ST_IDLE;
static volatile uint16_t state_tick = 0U;

ISR(TIMER1_OVF_vect) {
    if (state == ST_PULL) {
        if (++state_tick >= PULL_TICKS) {
            state = ST_HOLD;
            state_tick = 0U;
            OCR1A = DUTY_HOLD;
            PORTB |= (uint8_t)(1U << PB0); /* Assert UNLOCKED */
        }
    } else if (state == ST_HOLD) {
        if (++state_tick >= HOLD_TICKS) {
            state = ST_LOCKED;
            state_tick = 0U;
            OCR1A = DUTY_OFF;
            PORTB &= (uint8_t)~(1U << PB0); /* Auto-relock */
        }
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
    /* PB0 = UNLOCKED status, PB1 (OC1A) = MOSFET gate PWM */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* PD2 (di26) = digital unlock command input */
    DDRD &= (uint8_t)~(1U << PD2);

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1 = 200), prescaler = 8 -> 5.0 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = DUTY_OFF;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS11));
    TIMSK1 = (uint8_t)(1U << TOIE1);

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    uint8_t jam_cnt = 0U;
    hw_init();
    sei();

    for (;;) {
        uint8_t cmd_high = (PIND & (uint8_t)(1U << PD2)) ? 1U : 0U;

        cli();
        uint8_t st = state;
        sei();

        if (st == ST_IDLE && cmd_high) {
            cli();
            state      = ST_PULL;
            state_tick = 0U;
            OCR1A      = DUTY_PULL;
            PORTB     &= (uint8_t)~(1U << PB0);
            sei();
        }

        uint16_t i_adc = adc_read_ch0();
        if (st == ST_PULL || st == ST_HOLD) {
            if (i_adc >= JAM_ADC_TH) {
                if (++jam_cnt >= JAM_FILTER_N) {
                    cli();
                    state = ST_FAULT;
                    OCR1A = DUTY_OFF;
                    PORTB &= (uint8_t)~(1U << PB0);
                    sei();
                }
            } else {
                jam_cnt = 0U;
            }
        } else {
            jam_cnt = 0U;
        }
    }
}
