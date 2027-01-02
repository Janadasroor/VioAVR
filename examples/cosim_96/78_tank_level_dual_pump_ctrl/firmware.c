#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Industrial Fluid Tank Level Dual-Pump Lead/Lag Controller
 *
 * Level Transducer -> ADC0 (PC0, channel 16), AVcc = 5.0 V (0..5V = 0..100%)
 *   Lead Pump 1 (PB0, do8): ON > 60% (3.00 V, ADC > 614), OFF < 40% (2.00 V, ADC < 410)
 *   Lag  Pump 2 (PB1, do9): ON > 78% (3.90 V, ADC > 799), OFF < 65% (3.25 V, ADC < 666)
 */

#define P1_ON_ADC   614U    /* 3.00 V (60%) */
#define P1_OFF_ADC  410U    /* 2.00 V (40%) */
#define P2_ON_ADC   799U    /* 3.90 V (78%) */
#define P2_OFF_ADC  666U    /* 3.25 V (65%) */

static void adc_init(void)
{
    ADMUX = (1U << REFS0);                              /* AVcc ref, ADC0 */
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0); /* /32 = 500 kHz */
}

static uint16_t adc_read(void)
{
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

int main(void)
{
    DDRB |= (1U << PB0) | (1U << PB1);
    PORTB &= ~((1U << PB0) | (1U << PB1));

    adc_init();

    uint8_t p1_on = 0U;
    uint8_t p2_on = 0U;

    for (;;) {
        uint16_t lvl = adc_read();

        if (!p1_on && (lvl > P1_ON_ADC)) {
            p1_on = 1U;
        } else if (p1_on && (lvl < P1_OFF_ADC)) {
            p1_on = 0U;
        }

        if (!p2_on && (lvl > P2_ON_ADC)) {
            p2_on = 1U;
        } else if (p2_on && (lvl < P2_OFF_ADC)) {
            p2_on = 0U;
        }

        uint8_t out = 0U;
        if (p1_on) {
            out |= (1U << PB0);
        }
        if (p2_on) {
            out |= (1U << PB1);
        }
        PORTB = (PORTB & ~((1U << PB0) | (1U << PB1))) | out;
    }
}
