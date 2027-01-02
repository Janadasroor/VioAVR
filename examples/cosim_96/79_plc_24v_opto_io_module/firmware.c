#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * 24V Industrial PLC Opto-Isolated Digital I/O Module (ATmega328P @ 16 MHz)
 *
 * - PD2 (di26): Opto-isolated 24V field sensor input (active HIGH)
 * - PB0 (do8):  Isolated 24V relay coil driver output
 * - Software debounce: 30 consecutive 50 us samples = 1.50 ms
 */

#define DEBOUNCE_POLL_US    50
#define DEBOUNCE_COUNT      30U     /* 30 * 50 us = 1.50 ms */

static void io_init(void) {
    /* PD2 as input (external optocoupler stage drives full 0..5V) */
    DDRD &= ~(1 << PD2);

    /* PB0 as output, initially LOW (relay de-energized) */
    DDRB |= (1 << PB0);
    PORTB &= ~(1 << PB0);
}

int main(void) {
    uint8_t stable_state = 0U;
    uint8_t debounce_cnt = 0U;

    io_init();

    while (1) {
        uint8_t raw = (uint8_t)((PIND & (1 << PD2)) ? 1U : 0U);

        if (raw != stable_state) {
            debounce_cnt++;
            if (debounce_cnt >= DEBOUNCE_COUNT) {
                stable_state = raw;
                debounce_cnt = 0U;

                if (stable_state) {
                    PORTB |= (1 << PB0);
                } else {
                    PORTB &= ~(1 << PB0);
                }
            }
        } else {
            debounce_cnt = 0U;
        }

        _delay_us(DEBOUNCE_POLL_US);
    }

    return 0;
}
