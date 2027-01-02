#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * Guitar Tremolo Effect Pedal: Digital LFO -> Analog VCA (ATmega328P @ 16 MHz)
 *
 * - Timer1 Fast PWM 8-bit Mode 5 (62.5 kHz) on PB1 (OC1A / do9)
 * - 32-point sine LFO @ ~100 Hz (time-compressed for 12ms co-simulation)
 * - ADC0 (PC0 / ch16): Tremolo depth control knob (0..5V -> 0..100% depth)
 */

#define LFO_STEPS 32U

static const int8_t lfo_sine_lut[LFO_STEPS] = {
       0,   21,   42,   61,   78,   91,  102,  108,
     110,  108,  102,   91,   78,   61,   42,   21,
       0,  -21,  -42,  -61,  -78,  -91, -102, -108,
    -110, -108, -102,  -91,  -78,  -61,  -42,  -21
};

static void pwm_init(void) {
    /* PB1 (OC1A) as output */
    DDRB |= (1 << PB1);

    /* Fast PWM 8-bit Mode 5 (WGM12=1, WGM10=1), non-inverting OC1A, prescaler 1 */
    OCR1A = 128U;
    TCCR1A = (1 << COM1A1) | (1 << WGM10);
    TCCR1B = (1 << WGM12) | (1 << CS10);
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
    uint8_t idx = 0U;

    pwm_init();
    adc_init();

    while (1) {
        uint16_t depth_adc = adc_read();
        int16_t mod = (int16_t)(((int32_t)lfo_sine_lut[idx] * (int32_t)depth_adc) >> 10);
        int16_t duty = 128 + mod;

        if (duty > 255) {
            duty = 255;
        } else if (duty < 0) {
            duty = 0;
        }
        OCR1A = (uint8_t)duty;

        idx = (uint8_t)((idx + 1U) & (LFO_STEPS - 1U));

        /* ~52 us ADC + 260 us delay ≈ 312 us/step -> 32 steps ≈ 100 Hz LFO */
        _delay_us(260);
    }

    return 0;
}
