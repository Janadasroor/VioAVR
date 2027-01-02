#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * Pulse-Induction (PI) Metal Detector with Eddy-Current Decay Sampling
 * MCU: ATmega328P @ 16 MHz
 *
 * Coil drive    : PB0 (do8), 100 us ON pulse every ~1.0 ms
 * Decay sample  : PC0 (ADC0 / ch 16), sampled ~60 us after MOSFET turn-off
 * Detect output : PB1 (do9), HIGH when eddy-current decay tail exceeds baseline
 */

#define DETECT_THRESH_ADC  60U    /* ~0.29 V on amplified decay sense node */

static void io_init(void)
{
    /* PB0 (coil pulse), PB1 (METAL_DETECT) as outputs */
    DDRB  |= (1U << DDB0) | (1U << DDB1);
    PORTB &= (uint8_t)~((1U << PORTB0) | (1U << PORTB1));
}

static void adc_init(void)
{
    /* AVcc reference (5.0V), channel ADC0 (PC0), prescaler 32 -> 500 kHz */
    ADMUX  = (1U << REFS0);
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

int main(void)
{
    io_init();
    adc_init();

    /* Discard initial dummy conversion */
    (void)adc_read_ch0();

    for (;;) {
        /* 1. Energize search coil for 100 us */
        PORTB |= (1U << PORTB0);
        _delay_us(100);

        /* 2. Turn off MOSFET and wait 60 us for baseline flyback decay */
        PORTB &= (uint8_t)~(1U << PORTB0);
        _delay_us(60);

        /* 3. Sample eddy-current decay tail (~26 us conversion) */
        uint16_t sample = adc_read_ch0();

        /* 4. Assert METAL_DETECT if target tail exceeds baseline threshold */
        if (sample > DETECT_THRESH_ADC) {
            PORTB |= (1U << PORTB1);
        } else {
            PORTB &= (uint8_t)~(1U << PORTB1);
        }

        /* 5. Complete ~1.0 ms pulse repetition interval */
        _delay_us(814);
    }

    return 0;
}
