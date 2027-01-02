#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Differential Current Ground-Fault (GFCI / RCD) Trip Detector
 * ATmega328P @ 16 MHz
 *
 * - PB0 (do8): Breaker switch control (1 = closed/normal, 0 = tripped/open)
 * - PB1 (do9): Latched TRIP LED indicator (1 = fault tripped)
 * - ADC0 (PC0): Differential CT output (20 V/A; 30 mA = 0.6 V -> ADC 123)
 */

#define TRIP_ADC_THRESH 123U    /* 30 mA * 20 V/A = 0.60 V @ 5.0 V AVcc */
#define TRIP_DEBOUNCE   3U      /* Consecutive samples required (~156 us) */

static void io_init(void) {
    /* PB0 = breaker (normally closed / HIGH), PB1 = TRIP LED (LOW) */
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB = (uint8_t)((PORTB | (1 << PB0)) & ~(1 << PB1));
}

static void adc_init(void) {
    /* AVcc reference (5.0V), ADC0 (PC0) input */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);

    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    uint8_t fault_count = 0U;
    uint8_t tripped = 0U;

    io_init();
    adc_init();

    while (1) {
        if (!tripped) {
            uint16_t ct_adc = adc_read();

            if (ct_adc > TRIP_ADC_THRESH) {
                fault_count++;
                if (fault_count >= TRIP_DEBOUNCE) {
                    /* Open breaker and latch TRIP LED */
                    PORTB = (uint8_t)((PORTB & ~(1 << PB0)) | (1 << PB1));
                    tripped = 1U;
                }
            } else {
                fault_count = 0U;
            }
        }
    }

    return 0;
}
