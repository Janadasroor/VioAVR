#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * USB-C PD Fast-Role VBUS Active Bleed-Discharge & Safe 5V Detach Controller
 * Target: ATmega328P @ 16 MHz
 *
 * - PD2 (di26): CC detach input (1 = source attached, 0 = detached at t = 3 ms)
 * - PB0 (do8) : SW_BLEED active 20 ohm bleed resistor switch
 * - PB1 (do9) : VSAFE5V indicator (asserted once detached and V_bus <= 5.0 V)
 * - ADC0 (PC0, channel=16 via avr_adc_bridge): V_bus / 5 (40k / 10k divider)
 *     20.0 V -> 4.00 V -> 819 counts
 *      5.0 V -> 1.00 V -> 205 counts
 */

#define VSAFE5V_ADC     205U    /* 5.0 V / 5 / 5.0 V * 1024 = 204.8 counts */

static void io_init(void) {
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= ~((1 << PB0) | (1 << PB1));
    DDRD &= ~(1 << PD2);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/sample) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

int main(void) {
    io_init();
    adc_init();

    uint8_t vsafe5v = 0;

    while (1) {
        if (PIND & (1 << PD2)) {
            /* Source attached: keep bleed OFF and VSAFE5V cleared */
            vsafe5v = 0;
            PORTB &= ~((1 << PB0) | (1 << PB1));
        } else {
            uint16_t vbus_adc = adc_read();
            if (!vsafe5v && vbus_adc > VSAFE5V_ADC) {
                /* Active bleed discharge enabled until V_bus <= 5.0 V */
                PORTB |= (1 << PB0);
                PORTB &= ~(1 << PB1);
            } else {
                /* Reached safe 5 V threshold: open bleed switch & assert VSAFE5V */
                vsafe5v = 1;
                PORTB &= ~(1 << PB0);
                PORTB |= (1 << PB1);
            }
        }
    }

    return 0;
}
