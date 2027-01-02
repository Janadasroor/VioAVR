#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * Charge-Balanced Biphasic TENS Biomedical Nerve Stimulator
 * ATmega328P @ 16 MHz
 *
 * - PB0 (do8): Positive anodic phase (+24 V across tissue)
 * - PB1 (do9): Negative cathodic phase (-24 V across tissue)
 * - Strictly non-overlapping symmetric biphasic pulse train (500 Hz, 2.0 ms period):
 *     200 us anodic (+24 V) -> 50 us interphase gap -> 200 us cathodic (-24 V) -> 1550 us rest
 */

int main(void) {
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1));

    while (1) {
        /* Anodic positive phase: PB0=1, PB1=0 (200 us) */
        PORTB = (uint8_t)((PORTB & (uint8_t)~(1 << PB1)) | (1 << PB0));
        _delay_us(200);

        /* Interphase gap: both OFF (50 us) */
        PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1));
        _delay_us(50);

        /* Cathodic negative phase: PB0=0, PB1=1 (200 us) */
        PORTB = (uint8_t)((PORTB & (uint8_t)~(1 << PB0)) | (1 << PB1));
        _delay_us(200);

        /* Rest interval: both OFF (1550 us -> 2.0 ms total period) */
        PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1));
        _delay_us(1550);
    }

    return 0;
}
