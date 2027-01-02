#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

/*
 * Pan-Tompkins-style QRS R-peak detector (time-compressed ECG, R-R ~ 4.0 ms):
 *   Baseline = 1.50 V (~307 counts)
 *   T-wave   ≈ 1.9–2.0 V (~389–410 counts) -> rejected by threshold + blanking
 *   R-peak   ≈ 2.5–3.0 V (~512–614 counts)
 */
#define R_THRESH_ADC        450U    /* ~2.20 V */
#define PULSE_WIDTH_US      500U    /* 0.5 ms heartbeat pulse on PB0 */
#define BLANKING_MS         2U      /* 2.0 ms refractory blanking rejects T-wave */

static void gpio_init(void) {
    PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1));
    DDRB  |= (uint8_t)((1U << PB0) | (1U << PB1));
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    /* Prescaler = 32 (500 kHz ADC clock @ 16 MHz -> ~26 us/sample) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    uint16_t prev = 307U;

    gpio_init();
    adc_init();

    while (1) {
        uint16_t sample = adc_read0();
        int16_t slope = (int16_t)sample - (int16_t)prev;
        prev = sample;

        /* Detect sharp rising QRS R-peak above threshold */
        if (sample >= R_THRESH_ADC && slope >= 10) {
            /* Output clean 0.5 ms heartbeat pulse on PB0 & toggle HR indicator on PB1 */
            PORTB |= (uint8_t)(1U << PB0);
            PORTB ^= (uint8_t)(1U << PB1);
            _delay_us(PULSE_WIDTH_US);
            PORTB &= (uint8_t)~(1U << PB0);

            /* Refractory blanking window (rejects following T-wave) */
            _delay_ms(BLANKING_MS);
            prev = adc_read0();
        }
    }

    return 0;
}
