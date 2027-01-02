/*
 * CNC Axis Stepper Homing Sequence with Limit-Switch Endstop & Back-Off Zeroing
 * Target: ATmega328P @ 16 MHz
 *
 * - PB0 (do8):  STEP output (5 kHz via Timer0 CTC toggle every 100 us)
 * - PB1 (do9):  DIR output  (0 = negative toward home, 1 = positive back-off)
 * - PB2 (do10): HOMED_OK indicator (HIGH when homing sequence completes)
 * - PD2 (di26): Active-low normally-open home limit switch (endstop)
 *
 * State machine:
 *   1. HOME_SEEK    : DIR=0, step until PD2 reads LOW (endstop hit)
 *   2. HOME_BACKOFF : DIR=1, step until PD2 reads HIGH (endstop released)
 *   3. HOME_MARGIN  : DIR=1, step 5 additional margin pulses
 *   4. HOME_DONE    : Stop stepping (STEP=0), assert HOMED_OK=1
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define BACKOFF_MARGIN_STEPS 5U

typedef enum {
    HOME_SEEK = 0,
    HOME_BACKOFF,
    HOME_MARGIN,
    HOME_DONE
} home_state_t;

static volatile home_state_t state      = HOME_SEEK;
static volatile uint8_t      step_phase = 0U;
static volatile uint8_t      margin_cnt = 0U;

static inline uint8_t endstop_pressed(void)
{
    return ((PIND & (1U << PD2)) == 0U) ? 1U : 0U;
}

ISR(TIMER0_COMPA_vect)
{
    home_state_t st = state;

    if (st == HOME_DONE) {
        PORTB = (uint8_t)((PORTB & ~(1U << PB0)) | (1U << PB2));
        return;
    }

    if (step_phase == 0U) {
        /* Rising edge of STEP pulse */
        if (st == HOME_SEEK) {
            if (endstop_pressed() != 0U) {
                state = HOME_BACKOFF;
                PORTB |= (1U << PB1);          /* DIR = 1 (positive back-off) */
            } else {
                PORTB &= (uint8_t)~(1U << PB1);/* DIR = 0 (negative seek) */
            }
        } else if (st == HOME_BACKOFF) {
            if (endstop_pressed() == 0U) {
                state = HOME_MARGIN;
                margin_cnt = 0U;
            }
        }

        PORTB |= (1U << PB0);
        step_phase = 1U;
    } else {
        /* Falling edge of STEP pulse */
        PORTB &= (uint8_t)~(1U << PB0);
        step_phase = 0U;

        if (st == HOME_MARGIN) {
            uint8_t m = (uint8_t)(margin_cnt + 1U);
            margin_cnt = m;
            if (m >= BACKOFF_MARGIN_STEPS) {
                state = HOME_DONE;
                PORTB = (uint8_t)((PORTB & ~(1U << PB0)) | (1U << PB2));
            }
        }
    }
}

static void io_init(void)
{
    /* PB0 = STEP, PB1 = DIR, PB2 = HOMED_OK */
    DDRB  |= (1U << PB0) | (1U << PB1) | (1U << PB2);
    PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1) | (1U << PB2));

    /* PD2 = Endstop limit switch input with internal pull-up */
    DDRD  &= (uint8_t)~(1U << PD2);
    PORTD |= (1U << PD2);
}

static void timer0_init(void)
{
    /* CTC Mode 2, prescaler = 8 (2 MHz), OCR0A = 199 -> 100 us half-period (5 kHz STEP) */
    TCCR0A = (1U << WGM01);
    TCCR0B = (1U << CS01);
    OCR0A  = 199U;
    TIMSK0 = (1U << OCIE0A);
}

int main(void)
{
    io_init();
    timer0_init();
    sei();

    for (;;) {
        /* Homing state machine executes in TIMER0_COMPA_vect */
    }
}
