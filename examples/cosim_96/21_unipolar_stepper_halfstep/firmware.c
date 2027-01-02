#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Unipolar 4-Phase Stepper Motor Half-Step Chopper Drive
 * MCU: ATmega328P @ 16 MHz
 *
 * Coil outputs : PB0..PB3 (Phases A, B, C, D -> do8..do11)
 * Sequence     : 8-state half-step (A, AB, B, BC, C, CD, D, DA)
 * Step rate    : 1.0 ms per half-step (1000 half-steps/s)
 * Chopping     : 20 kHz PWM (50 us period, 70% duty: 35 us ON / 15 us OFF)
 */

#define CHOP_ON_TICKS    560U    /* 35 us @ 16 MHz */
#define CHOP_OFF_TICKS   240U    /* 15 us @ 16 MHz (total 800 ticks = 50 us = 20 kHz) */
#define CYCLES_PER_STEP  20U     /* 20 * 50 us = 1.0 ms per half-step */

static const uint8_t halfstep_seq[8] = {
    0x01U, /* A  */
    0x03U, /* AB */
    0x02U, /* B  */
    0x06U, /* BC */
    0x04U, /* C  */
    0x0CU, /* CD */
    0x08U, /* D  */
    0x09U  /* DA */
};

static volatile uint8_t g_step_idx    = 0U;
static volatile uint8_t g_cycle_cnt   = 0U;
static volatile uint8_t g_chop_on     = 1U;

static void io_init(void)
{
    /* PB0..PB3 as outputs, start with phase A active */
    DDRB  |= 0x0FU;
    PORTB  = (uint8_t)((PORTB & 0xF0U) | halfstep_seq[0]);
}

static void timer1_init(void)
{
    /* Timer1 CTC mode (WGM12=1), prescaler=1 (16 MHz, 62.5 ns/tick) */
    TCCR1A = 0U;
    TCNT1  = 0U;
    OCR1A  = CHOP_ON_TICKS - 1U;
    TIFR1 |= (1U << OCF1A);
    TIMSK1 = (1U << OCIE1A);
    TCCR1B = (1U << WGM12) | (1U << CS10);
}

ISR(TIMER1_COMPA_vect)
{
    if (g_chop_on) {
        /* End of ON interval -> turn coils off for current-chopping freewheel */
        PORTB &= 0xF0U;
        OCR1A  = CHOP_OFF_TICKS - 1U;
        g_chop_on = 0U;
    } else {
        /* End of OFF interval -> advance half-step every 1.0 ms */
        g_cycle_cnt++;
        if (g_cycle_cnt >= CYCLES_PER_STEP) {
            g_cycle_cnt = 0U;
            g_step_idx = (uint8_t)((g_step_idx + 1U) & 0x07U);
        }
        PORTB = (uint8_t)((PORTB & 0xF0U) | halfstep_seq[g_step_idx]);
        OCR1A = CHOP_ON_TICKS - 1U;
        g_chop_on = 1U;
    }
}

int main(void)
{
    io_init();
    timer1_init();
    sei();

    for (;;) {
        /* All timing handled deterministically by Timer1 ISR */
    }

    return 0;
}
