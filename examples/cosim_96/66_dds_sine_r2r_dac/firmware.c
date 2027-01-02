#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * 64-entry 6-bit sine lookup table (0..63, centered at 32)
 */
static const uint8_t sine_lut[64] = {
    32, 35, 38, 41, 44, 47, 50, 52,
    55, 57, 59, 60, 62, 62, 63, 63,
    63, 63, 62, 62, 60, 59, 57, 55,
    52, 50, 47, 44, 41, 38, 35, 32,
    29, 26, 23, 20, 17, 14, 11,  9,
     6,  4,  2,  1,  0,  0,  0,  0,
     0,  0,  1,  2,  4,  6,  9, 11,
    14, 17, 20, 23, 26, 29, 31, 32
};

/*
 * Timer0 CTC sample rate: F_CPU / (8 * (61 + 1)) = 32,258.06 Hz
 * 16-bit phase accumulator tuning word: M = f_out * 65536 / 32258.06
 *   500 Hz  -> 1016
 *   1000 Hz -> 2032
 */
#define TW_500HZ    1016U
#define TW_1000HZ   2032U

static volatile uint16_t g_phase = 0U;
static volatile uint16_t g_tuning_word = TW_500HZ;

ISR(TIMER0_COMPA_vect) {
    uint16_t p = g_phase;
    p += g_tuning_word;
    g_phase = p;
    PORTB = sine_lut[p >> 10];
}

static void timer0_init(void) {
    /* PB0..PB5 as 6-bit R-2R DAC outputs */
    DDRB |= 0x3FU;
    PORTB = 32U;

    /* Timer0 CTC mode (WGM01=1), prescaler = 8 (CS01=1), OCR0A = 61 (~32.26 kHz) */
    TCCR0A = (uint8_t)(1U << WGM01);
    TCCR0B = (uint8_t)(1U << CS01);
    OCR0A  = 61U;
    TIMSK0 = (uint8_t)(1U << OCIE0A);
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    /* Prescaler = 32 (500 kHz ADC clock @ 16 MHz) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion */
    }
    return ADC;
}

int main(void) {
    timer0_init();
    adc_init();
    sei();

    while (1) {
        uint16_t knob = adc_read0();
        uint16_t tw = (knob >= 512U) ? TW_1000HZ : TW_500HZ;
        cli();
        g_tuning_word = tw;
        sei();
    }

    return 0;
}
