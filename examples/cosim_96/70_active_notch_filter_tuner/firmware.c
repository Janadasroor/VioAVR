#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Digitally Switched Series-LC Shunt Notch Filter Hum Suppressor (500 Hz)
 *
 * Input:
 *   PD2 (di26): Notch enable command (0 = bypass, 1 = engage 500 Hz notch)
 *
 * Outputs:
 *   PB0 (do8):  Notch shunt switch control (1 = engaged, 0 = bypassed)
 *   PB1 (do9):  NOTCH_ACTIVE LED indicator
 */

int main(void)
{
    /* PB0 (notch switch) and PB1 (NOTCH_ACTIVE LED) as outputs, initially OFF */
    DDRB |= (1U << PB0) | (1U << PB1);
    PORTB &= ~((1U << PB0) | (1U << PB1));

    /* PD2 (di26) as digital input */
    DDRD &= ~(1U << PD2);

    for (;;) {
        if (PIND & (1U << PD2)) {
            PORTB |= (1U << PB0) | (1U << PB1);
        } else {
            PORTB &= ~((1U << PB0) | (1U << PB1));
        }
    }
}
