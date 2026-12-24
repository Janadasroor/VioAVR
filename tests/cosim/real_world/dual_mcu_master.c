#define F_CPU 16000000UL
#include <avr/io.h>
#include <util/delay.h>

/* Master MCU: generates 200 us HIGH / 200 us LOW control pulse on PB5. */
int main(void) {
    DDRB |= (1 << PB5);
    while (1) {
        PORTB |= (1 << PB5);
        _delay_us(200);
        PORTB &= ~(1 << PB5);
        _delay_us(200);
    }
}
