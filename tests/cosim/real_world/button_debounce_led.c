#define F_CPU 16000000UL
#include <avr/io.h>
#include <util/delay.h>

/* Software debounce on PD2 -> PB5 output.
 * Requires PD2 to stay continuously HIGH for ~40 us before latching PB5 HIGH,
 * rejecting short contact-bounce glitches (e.g. 5 us).
 */
int main(void) {
    DDRD &= ~(1 << PD2);
    PORTD &= ~(1 << PD2);
    DDRB |= (1 << PB5);
    PORTB &= ~(1 << PB5);

    uint8_t count = 0;
    while (1) {
        if (PIND & (1 << PD2)) {
            if (count < 8) count++;
            if (count >= 8) PORTB |= (1 << PB5);
        } else {
            count = 0;
            PORTB &= ~(1 << PB5);
        }
        _delay_us(5);
    }
}
