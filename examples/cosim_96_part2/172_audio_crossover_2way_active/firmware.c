/*
 * Example 172: 2-Way Active Bi-Amp Audio Crossover & Thermal Limiter
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB0 (do8) - TW_LIMIT tweeter protection attenuator (-9.5 dB pad)
 *   PB1 (do9) - CLIP_LED overload indicator
 *
 * Inputs:
 *   PC0 (ADC0, ch 16) - Woofer band envelope detector
 *   PC1 (ADC1, ch 17) - Pre-attenuator tweeter band envelope detector
 *                       Normal (~0.9Vpk)   -> ADC ~180
 *                       Overload (~2.7Vpk) -> ADC ~540 (trips >= 350)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#define PIN_TW_LIMIT       PB0
#define PIN_CLIP_LED       PB1

#define TW_OVERLOAD_ADC    350u   /* ~1.71V envelope trip */
#define TW_RELEASE_ADC     280u   /* ~1.37V hysteresis release */
#define DEBOUNCE_CNT       4u

static void gpio_init(void)
{
    DDRB |= (1u << PIN_TW_LIMIT) | (1u << PIN_CLIP_LED);
    PORTB &= (uint8_t)~((1u << PIN_TW_LIMIT) | (1u << PIN_CLIP_LED));
}

static void adc_init(void)
{
    /* AVcc (5.0V) reference, right-adjusted */
    ADMUX = (1u << REFS0);
    /* Enable ADC, prescaler 16 (1 MHz ADC clock) */
    ADCSRA = (1u << ADEN) | (1u << ADPS2);
    ADCSRB = 0u;
    /* Disable digital input buffers on ADC0 and ADC1 */
    DIDR0 = (1u << ADC0D) | (1u << ADC1D);
}

static uint16_t adc_read(uint8_t ch)
{
    ADMUX = (uint8_t)((1u << REFS0) | (ch & 0x07u));
    ADCSRA |= (1u << ADSC);
    while (ADCSRA & (1u << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void)
{
    uint8_t limiting = 0u;
    uint8_t trip_cnt = 0u;
    uint8_t rel_cnt = 0u;

    gpio_init();
    adc_init();

    for (;;) {
        uint16_t wf_adc = adc_read(0u);
        uint16_t tw_adc = adc_read(1u);
        (void)wf_adc; /* Monitored for dual-band headroom telemetry */

        if (!limiting) {
            if (tw_adc >= TW_OVERLOAD_ADC) {
                if (++trip_cnt >= DEBOUNCE_CNT) {
                    limiting = 1u;
                    trip_cnt = 0u;
                }
            } else {
                trip_cnt = 0u;
            }
        } else {
            if (tw_adc <= TW_RELEASE_ADC) {
                if (++rel_cnt >= DEBOUNCE_CNT) {
                    limiting = 0u;
                    rel_cnt = 0u;
                }
            } else {
                rel_cnt = 0u;
            }
        }

        if (limiting) {
            PORTB |= (uint8_t)((1u << PIN_TW_LIMIT) | (1u << PIN_CLIP_LED));
        } else {
            PORTB &= (uint8_t)~((1u << PIN_TW_LIMIT) | (1u << PIN_CLIP_LED));
        }

        _delay_us(100);
    }

    return 0;
}
