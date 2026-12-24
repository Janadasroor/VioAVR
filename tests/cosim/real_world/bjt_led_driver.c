#define F_CPU 16000000UL
#include <avr/io.h>
#include <util/delay.h>

/* Drives an NPN (2N2222) low-side LED driver stage on PB5 (D13). */
int main(void) {
    DDRB |= (1 << PB5);
    while (1) {
        PORTB |= (1 << PB5);
        _delay_us(500);
        PORTB &= ~(1 << PB5);
        _delay_us(500);
    }
}
