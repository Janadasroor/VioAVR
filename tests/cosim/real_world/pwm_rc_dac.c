#define F_CPU 16000000UL
#include <avr/io.h>
#include <util/delay.h>

/* Timer0 Fast PWM on PD6 (OC0A) at 16 MHz / 256 = 62.5 kHz.
 * Phase 1 (0 .. 2 ms):   25% duty (OCR0A = 63  -> ~1.25 V after RC filter)
 * Phase 2 (2 .. 4 ms):   75% duty (OCR0A = 191 -> ~3.75 V after RC filter)
 */
int main(void) {
    DDRD |= (1 << PD6);
    TCCR0A = (1 << COM0A1) | (1 << WGM01) | (1 << WGM00);
    TCCR0B = (1 << CS00); /* prescaler = 1 -> 62.5 kHz PWM */
    OCR0A = 63;

    _delay_ms(2);
    OCR0A = 191;

    while (1) {
        _delay_ms(1);
    }
}
