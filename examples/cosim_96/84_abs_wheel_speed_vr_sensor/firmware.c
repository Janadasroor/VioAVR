#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Automotive ABS Variable-Reluctance (VR) Wheel-Speed Sensor & Lock-Up Modulator
 * ATmega328P @ 16 MHz
 *
 * - PD2 (INT0, di26): Conditioned zero-crossing VR tone-ring pulse input
 * - PB0 (do8):        ABS hydraulic pressure-release solenoid
 * - PB1 (do9):        ABS_ACTIVE indicator output
 * - Timer1 prescaler 8 -> 2 MHz (0.5 us/tick)
 *   - 1000 Hz rolling wheel: T = 1.0 ms = 2000 ticks
 *   -  200 Hz lock-up wheel: T = 5.0 ms = 10000 ticks
 *   - Lock-up threshold:     T > 2.0 ms = 4000 ticks (< 500 Hz)
 */

#define LOCKUP_TICKS  4000U   /* 2.0 ms @ 2 MHz */

static volatile uint16_t last_period = 2000U;
static volatile uint8_t  edge_seen   = 0;

ISR(INT0_vect) {
    uint16_t now = TCNT1;
    TCNT1 = 0;
    if (edge_seen) {
        last_period = now;
    } else {
        edge_seen = 1;
    }
}

static void hw_init(void) {
    /* PB0 (solenoid) & PB1 (ABS_ACTIVE) outputs, initially OFF */
    DDRB  |= (1 << PB0) | (1 << PB1);
    PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1));

    /* PD2 (INT0) input */
    DDRD  &= (uint8_t)~(1 << PD2);
    PORTD &= (uint8_t)~(1 << PD2);

    /* Timer1 normal mode, prescaler = 8 (2 MHz, 0.5 us/tick) */
    TCCR1A = 0;
    TCCR1B = (1 << CS11);
    TCNT1  = 0;

    /* INT0 rising-edge trigger */
    EICRA = (1 << ISC01) | (1 << ISC00);
    EIFR  = (1 << INTF0);
    EIMSK = (1 << INT0);
}

int main(void) {
    hw_init();
    sei();

    while (1) {
        cli();
        uint16_t live_t = TCNT1;
        uint16_t per    = last_period;
        uint8_t  seen   = edge_seen;
        sei();

        if (seen && ((live_t > LOCKUP_TICKS) || (per > LOCKUP_TICKS))) {
            PORTB |= (1 << PB0) | (1 << PB1);
        } else {
            PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1));
        }
    }

    return 0;
}
