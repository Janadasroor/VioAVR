/*
 * Chromatic Guitar Tuner (Zero-Crossing Pitch Detector -> Flat / In-Tune / Sharp)
 * VioAVR + VioMATRIXC Co-Simulation Example 176 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 free-running @ 2.0 MHz (prescaler = 8, 0.5 us/tick)
 *   - Zero-crossing rising-edge period measurement on PD2 (di26)
 *   - Target pitch: A4 = 440 Hz (4545 ticks)
 *       Flat   (< 417 Hz, period > 4800):  LED_FLAT  (PB0/do8)  = HIGH
 *       In-Tune (417..471 Hz, 4250..4800): LED_TUNE  (PB1/do9)  = HIGH
 *       Sharp  (> 471 Hz, period < 4250):  LED_SHARP (PB2/do10) = HIGH
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdint.h>

#define MIN_VALID_TICKS 1000U  /* Reject > 2.0 kHz glitches */
#define TICKS_FLAT_TH   4800U  /* > 2.40 ms -> < 417 Hz (Flat) */
#define TICKS_SHARP_TH  4250U  /* < 2.125 ms -> > 471 Hz (Sharp) */

static void hw_init(void) {
    /* PB0=LED_FLAT, PB1=LED_TUNE, PB2=LED_SHARP */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2));
    PORTB = 0U;

    /* PD2 (di26) = Schmitt trigger zero-crossing comparator input */
    DDRD &= (uint8_t)~(1U << PD2);

    /* Timer1: Normal mode, prescaler = 8 -> 2.0 MHz (0.5 us per tick) */
    TCCR1A = 0U;
    TCCR1B = (uint8_t)(1U << CS11);
    TCNT1  = 0U;
}

int main(void) {
    uint8_t  prev_in  = 0U;
    uint8_t  has_edge = 0U;
    uint16_t last_t   = 0U;

    hw_init();

    for (;;) {
        uint8_t cur_in = (PIND & (uint8_t)(1U << PD2)) ? 1U : 0U;

        if (cur_in && !prev_in) {
            uint16_t now = TCNT1;
            if (has_edge) {
                uint16_t period = (uint16_t)(now - last_t);
                if (period >= MIN_VALID_TICKS) {
                    if (period > TICKS_FLAT_TH) {
                        PORTB = (uint8_t)(1U << PB0); /* LED_FLAT */
                    } else if (period < TICKS_SHARP_TH) {
                        PORTB = (uint8_t)(1U << PB2); /* LED_SHARP */
                    } else {
                        PORTB = (uint8_t)(1U << PB1); /* LED_TUNE */
                    }
                }
            } else {
                has_edge = 1U;
            }
            last_t = now;
        }
        prev_in = cur_in;
    }
}
