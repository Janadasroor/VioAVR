#include <avr/io.h>

/* Slave MCU: reads master enable on PD2 and drives inverted gate signal on PB5. */
int main(void) {
    DDRD &= ~(1 << PD2);
    PORTD &= ~(1 << PD2);
    DDRB |= (1 << PB5);

    while (1) {
        if (PIND & (1 << PD2))
            PORTB &= ~(1 << PB5);
        else
            PORTB |= (1 << PB5);
    }
}
