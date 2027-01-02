#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * 4-Cell Li-Ion BMS Passive Bleed Cell Balancer & OVP/UVP
 * MCU: ATmega328P @ 16 MHz
 *
 * Cell voltage sense : ADC0..ADC3 (PC0..PC3, 0..5.0V -> 0..1023)
 * Bleed MOSFET drive : PB0..PB3 (do8..do11) -> 10 ohm passive bleed resistors
 * OVP/UVP fault flag : PB4 (do12), HIGH if any cell > 4.20V or < 3.00V
 */

#define NUM_CELLS        4U
#define BAL_THRESH_ADC   6U     /* ~29.3 mV (6 * 5000 / 1024) */
#define OVP_THRESH_ADC   860U   /* 4.20 V */
#define UVP_THRESH_ADC   614U   /* 3.00 V */

static void io_init(void)
{
    /* PB0..PB3 bleed outputs, PB4 OVP/UVP fault output */
    DDRB  |= 0x1FU;
    PORTB &= (uint8_t)~0x1FU;
}

static void adc_init(void)
{
    /* AVcc reference (5.0V), prescaler 16 -> 1 MHz ADC clock (~13 us / conv) */
    ADMUX  = (1U << REFS0);
    ADCSRA = (1U << ADEN) | (1U << ADPS2);
}

static uint16_t adc_read(uint8_t ch)
{
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

int main(void)
{
    uint16_t vc[NUM_CELLS];

    io_init();
    adc_init();

    /* Discard initial dummy conversion */
    (void)adc_read(0U);

    for (;;) {
        uint16_t vmin = 1023U;
        uint8_t fault = 0U;

        /* Quiet measurement window: turn off bleed switches while sampling */
        PORTB &= (uint8_t)~0x0FU;

        for (uint8_t i = 0U; i < NUM_CELLS; i++) {
            vc[i] = adc_read(i);
            if (vc[i] < vmin) {
                vmin = vc[i];
            }
            if ((vc[i] > OVP_THRESH_ADC) || (vc[i] < UVP_THRESH_ADC)) {
                fault = 1U;
            }
        }

        uint8_t out = 0U;
        for (uint8_t i = 0U; i < NUM_CELLS; i++) {
            if (vc[i] > (uint16_t)(vmin + BAL_THRESH_ADC)) {
                out |= (uint8_t)(1U << i);
            }
        }

        if (fault) {
            out |= (1U << 4); /* PB4 OVP/UVP flag */
        }

        PORTB = (uint8_t)((PORTB & 0xE0U) | out);
        _delay_us(40);
    }

    return 0;
}
