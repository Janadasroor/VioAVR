#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * NAMUR NE43 thresholds with 200 ohm burden resistor (AVcc = 5.0V, 10-bit ADC):
 *   < 3.6 mA -> < 0.72 V -> < 147 counts : WIRE_BREAK (PB1)
 *   > 21.0 mA -> > 4.20 V -> > 860 counts : OVERRANGE  (PB2)
 *   otherwise                              : LOOP_OK    (PB0)
 */
#define NE43_BREAK_ADC      147U
#define NE43_OVERRANGE_ADC  860U

static void gpio_init(void) {
    PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1) | (1U << PB2));
    DDRB  |= (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2));
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    /* Prescaler = 32 (500 kHz ADC clock @ 16 MHz) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    gpio_init();
    adc_init();

    while (1) {
        uint16_t raw = adc_read0();
        uint8_t flags;

        if (raw < NE43_BREAK_ADC) {
            flags = (uint8_t)(1U << PB1); /* WIRE_BREAK */
        } else if (raw > NE43_OVERRANGE_ADC) {
            flags = (uint8_t)(1U << PB2); /* OVERRANGE */
        } else {
            flags = (uint8_t)(1U << PB0); /* LOOP_OK */
        }

        PORTB = (uint8_t)((PORTB & (uint8_t)~0x07U) | flags);
    }

    return 0;
}
