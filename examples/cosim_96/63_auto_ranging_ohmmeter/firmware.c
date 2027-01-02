#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * 3-Range Auto-Ranging Digital Ohmmeter (ATmega328P @ 16 MHz)
 *
 * - Reference resistor selection (one active at a time):
 *     - Range 0: PB0 (do8)  -> R_ref0 = 100 ohm
 *     - Range 1: PB1 (do9)  -> R_ref1 = 1k ohm
 *     - Range 2: PB2 (do10) -> R_ref2 = 10k ohm
 * - Range code output:
 *     - PB3 (do11): bit 0
 *     - PB4 (do12): bit 1
 * - ADC0 (PC0 / ch16): V_dut across unknown resistor R_dut
 *     - Keeps V_dut within mid-scale window [1.0V, 4.0V] (ADC [205, 819])
 */

#define V_LOW_ADC   205U    /* 1.00 V @ 5.0V AVcc -> decrease R_ref range */
#define V_HIGH_ADC  819U    /* 4.00 V @ 5.0V AVcc -> increase R_ref range */

static void apply_range(uint8_t range) {
    uint8_t out = (uint8_t)((1U << range) | ((range & 0x03U) << PB3));
    PORTB = (uint8_t)((PORTB & ~0x1FU) | out);
}

static void io_init(void) {
    /* PB0..PB4 as outputs */
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2) | (1 << PB3) | (1 << PB4);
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
    uint8_t range = 1U;     /* Start at middle range (1k ohm) */

    io_init();
    adc_init();
    apply_range(range);
    _delay_us(60);

    while (1) {
        uint16_t v_adc = adc_read();

        if ((v_adc > V_HIGH_ADC) && (range < 2U)) {
            range++;
            apply_range(range);
            _delay_us(60);
        } else if ((v_adc < V_LOW_ADC) && (range > 0U)) {
            range--;
            apply_range(range);
            _delay_us(60);
        }
    }

    return 0;
}
