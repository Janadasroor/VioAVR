#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * ADC Scaling (AVcc = 5.0V, 10-bit, 30k/10k divider -> V/4):
 *   12.2V -> 3.05V -> 625 counts
 *   12.0V -> 3.00V -> 614 counts
 *   0.15V difference -> 0.0375V -> ~8 counts
 */
#define THRESH_ON_COUNTS    8
#define THRESH_OFF_COUNTS   10

static void gpio_init(void) {
    /* PB1 (Rail A gate) and PB2 (Rail B gate) as outputs, initially OFF */
    PORTB &= (uint8_t)~((1U << PB1) | (1U << PB2));
    DDRB |= (uint8_t)((1U << PB1) | (1U << PB2));
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    /* Enable ADC, prescaler = 32 (500 kHz ADC clock -> ~26 us/conversion) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    uint8_t rail_a_on = 0U;
    uint8_t rail_b_on = 0U;

    gpio_init();
    adc_init();

    while (1) {
        int16_t va   = (int16_t)adc_read(0U); /* ADC0: V_a / 4 */
        int16_t vb   = (int16_t)adc_read(1U); /* ADC1: V_b / 4 */
        int16_t vbus = (int16_t)adc_read(2U); /* ADC2: V_bus / 4 */

        /* Rail A ideal-diode comparator with hysteresis */
        if (rail_a_on) {
            if (va < (vbus - THRESH_OFF_COUNTS)) {
                rail_a_on = 0U;
            }
        } else {
            if (va >= (vbus - THRESH_ON_COUNTS)) {
                rail_a_on = 1U;
            }
        }

        /* Rail B ideal-diode comparator with hysteresis */
        if (rail_b_on) {
            if (vb < (vbus - THRESH_OFF_COUNTS)) {
                rail_b_on = 0U;
            }
        } else {
            if (vb >= (vbus - THRESH_ON_COUNTS)) {
                rail_b_on = 1U;
            }
        }

        uint8_t port = PORTB;
        if (rail_a_on) {
            port |= (uint8_t)(1U << PB1);
        } else {
            port &= (uint8_t)~(1U << PB1);
        }
        if (rail_b_on) {
            port |= (uint8_t)(1U << PB2);
        } else {
            port &= (uint8_t)~(1U << PB2);
        }
        PORTB = port;
    }

    return 0;
}
