/*
 * Example 164: Industrial Chemical Tank pH Neutralizer
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB0 (do8)  - BASE_PUMP (HIGH injects base reagent, raises pH)
 *   PB1 (do9)  - ACID_PUMP (HIGH injects acid reagent, lowers pH)
 *   PB2 (do10) - PH_NEUTRAL indicator (HIGH when v_ph in [2.34V, 2.66V])
 *
 * Input:
 *   PC0 (ADC0, ch 16) - Buffered high-Z pH glass electrode voltage
 *                       1.20V = acidic (pH 4.5), 2.50V = neutral (pH 7.0),
 *                       3.80V = alkaline (pH 9.5)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#define PIN_BASE_PUMP     PB0
#define PIN_ACID_PUMP     PB1
#define PIN_PH_NEUTRAL    PB2

/* Deadband hysteresis around neutral setpoint (2.50V -> ADC 512) */
#define BASE_ON_ADC       496u   /* < 2.42V -> start base pump */
#define BASE_OFF_ADC      508u   /* >= 2.48V -> stop base pump */
#define ACID_ON_ADC       528u   /* > 2.58V -> start acid pump */
#define ACID_OFF_ADC      516u   /* <= 2.52V -> stop acid pump */

#define NEUTRAL_MIN_ADC   480u   /* ~2.34V */
#define NEUTRAL_MAX_ADC   544u   /* ~2.66V */

static void gpio_init(void)
{
    DDRB |= (1u << PIN_BASE_PUMP) | (1u << PIN_ACID_PUMP) | (1u << PIN_PH_NEUTRAL);
    PORTB &= (uint8_t)~((1u << PIN_BASE_PUMP) | (1u << PIN_ACID_PUMP) | (1u << PIN_PH_NEUTRAL));
}

static void adc_init(void)
{
    /* AVcc (5.0V) reference, right-adjusted, channel 0 (PC0/ADC0) */
    ADMUX = (1u << REFS0);
    /* Enable ADC, prescaler 16 (1 MHz ADC clock) */
    ADCSRA = (1u << ADEN) | (1u << ADPS2);
    ADCSRB = 0u;
    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1u << ADC0D);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1u << ADSC);
    while (ADCSRA & (1u << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void)
{
    uint8_t base_on = 0u;
    uint8_t acid_on = 0u;

    gpio_init();
    adc_init();

    for (;;) {
        uint16_t ph_adc = adc_read_ch0();

        /* Base pump hysteresis (mutually exclusive with acid pump) */
        if (!base_on && (ph_adc < BASE_ON_ADC)) {
            base_on = 1u;
            acid_on = 0u;
        } else if (base_on && (ph_adc >= BASE_OFF_ADC)) {
            base_on = 0u;
        }

        /* Acid pump hysteresis (mutually exclusive with base pump) */
        if (!acid_on && (ph_adc > ACID_ON_ADC)) {
            acid_on = 1u;
            base_on = 0u;
        } else if (acid_on && (ph_adc <= ACID_OFF_ADC)) {
            acid_on = 0u;
        }

        uint8_t portb_val = PORTB;
        if (base_on) {
            portb_val |= (1u << PIN_BASE_PUMP);
        } else {
            portb_val &= (uint8_t)~(1u << PIN_BASE_PUMP);
        }

        if (acid_on) {
            portb_val |= (1u << PIN_ACID_PUMP);
        } else {
            portb_val &= (uint8_t)~(1u << PIN_ACID_PUMP);
        }

        if ((ph_adc >= NEUTRAL_MIN_ADC) && (ph_adc <= NEUTRAL_MAX_ADC)) {
            portb_val |= (1u << PIN_PH_NEUTRAL);
        } else {
            portb_val &= (uint8_t)~(1u << PIN_PH_NEUTRAL);
        }

        PORTB = portb_val;
        _delay_us(50);
    }

    return 0;
}
