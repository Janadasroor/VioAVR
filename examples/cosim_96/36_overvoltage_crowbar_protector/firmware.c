#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Fast Overvoltage Crowbar & Series Disconnect Protection Circuit
 * ATmega328P @ 16 MHz
 *
 * - PB0 (do8): Series disconnect switch (1 = ON/normal, 0 = OPEN/tripped)
 * - PB1 (do9): Shunt crowbar switch     (0 = OFF/normal, 1 = CLAMP/tripped)
 * - ADC0 (PC0, ch16): Samples V_load / 3 (20k / 10k divider)
 *   - Trip threshold: V_load > 5.8 V -> V_fb > 1.933 V -> ADC > 396
 */

#define OVP_ADC_THRESH  396U    /* (5.8 / 3.0) / 5.0 * 1024 = 395.95 */

static void hw_init(void) {
    DDRB |= (1 << PB0) | (1 << PB1);
    /* Normal operating state: series switch ON (PB0=1), crowbar OFF (PB1=0) */
    PORTB = (uint8_t)((PORTB & (uint8_t)~(1 << PB1)) | (1 << PB0));

    /* AVcc reference (5.0V), ADC0 (PC0), prescaler 16 -> 1 MHz (~13 us/sample) */
    ADMUX  = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    hw_init();

    uint8_t tripped = 0;

    while (1) {
        if (!tripped) {
            uint16_t sample = adc_read();
            if (sample > OVP_ADC_THRESH) {
                /* Atomic trip: open series disconnect (PB0=0) and fire crowbar (PB1=1) */
                PORTB = (uint8_t)((PORTB & (uint8_t)~(1 << PB0)) | (1 << PB1));
                tripped = 1;
            }
        }
    }

    return 0;
}
