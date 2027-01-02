#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * IEC 62386 DALI-Curve Logarithmic LED Dimmer
 * ATmega328P @ 16 MHz
 *
 * - ADC0 (PC0, ch16): Linear 0..5 V dimmer command (10-bit: 0..1023)
 * - 33-entry 16-bit logarithmic DALI LUT: duty = 1023 * 10^((x - 1) * 3)
 *   with linear interpolation between entries.
 * - Timer1 10-bit Fast PWM (Mode 7, TOP = 1023 -> 15.625 kHz) on PB1 (OC1A, do9)
 */

static const uint16_t dali_lut[33] = {
       1,    1,    2,    2,    2,    3,    4,    5,
       6,    7,    9,   11,   14,   17,   21,   26,
      32,   40,   50,   62,   77,   95,  118,  147,
     182,  226,  280,  348,  431,  535,  664,  824,
    1023
};

static uint16_t dali_map(uint16_t adc_val) {
    /* Map 0..1023 -> index 0..32 with 5-bit fractional interpolation */
    uint8_t idx = (uint8_t)(adc_val >> 5);
    uint8_t frac = (uint8_t)(adc_val & 0x1FU);
    if (idx >= 32U) {
        return 1023U;
    }
    uint16_t y0 = dali_lut[idx];
    uint16_t y1 = dali_lut[idx + 1U];
    return (uint16_t)(y0 + (((uint32_t)(y1 - y0) * frac) >> 5));
}

static void hw_init(void) {
    DDRB |= (1 << PB1);
    OCR1A = 1U;
    /* Timer1 Fast PWM 10-bit (Mode 7: WGM12=1, WGM11=1, WGM10=1), non-inverting OC1A */
    TCCR1A = (1 << COM1A1) | (1 << WGM11) | (1 << WGM10);
    TCCR1B = (1 << WGM12)  | (1 << CS10);

    /* AVcc reference (5.0V), ADC0 (PC0), prescaler 32 -> 500 kHz ADC clock */
    ADMUX  = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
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

    while (1) {
        uint16_t cmd = adc_read();
        OCR1A = dali_map(cmd);
    }

    return 0;
}
