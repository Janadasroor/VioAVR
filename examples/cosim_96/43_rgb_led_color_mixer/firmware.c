/*
 * Example 43: 3-Channel Gamma-Corrected RGB LED Color Mixer
 * MCU: ATmega328P @ 16 MHz
 *
 * Hardware PWM Outputs (8-bit Fast PWM @ 62.5 kHz, prescaler = 1):
 *   Red:   Timer0 OC0A -> PD6 (do30)
 *   Green: Timer0 OC0B -> PD5 (do29)
 *   Blue:  Timer1 OC1A -> PB1 (do9)
 *
 * Hue Input:
 *   PC0 (ADC0, ch16): 0..5V PWL ramp mapped to 0..255 hue
 *   Color wheel peaks centered for smooth mixing:
 *     Red peak   at hue ~=  51 (~2.0 ms)
 *     Green peak at hue ~= 128 (~5.0 ms)
 *     Blue peak  at hue ~= 217 (~8.5 ms)
 *   Output duties pass through an 8-bit gamma-2.2 LUT.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/pgmspace.h>
#include <stdint.h>

static const uint8_t PROGMEM gamma22[256] = {
      0u,   0u,   0u,   0u,   0u,   0u,   0u,   0u,   0u,   0u,   0u,   0u,   0u,   0u,   0u,   1u,
      1u,   1u,   1u,   1u,   1u,   1u,   1u,   1u,   1u,   2u,   2u,   2u,   2u,   2u,   2u,   2u,
      3u,   3u,   3u,   3u,   3u,   4u,   4u,   4u,   4u,   5u,   5u,   5u,   5u,   6u,   6u,   6u,
      6u,   7u,   7u,   7u,   8u,   8u,   8u,   9u,   9u,   9u,  10u,  10u,  11u,  11u,  11u,  12u,
     12u,  13u,  13u,  13u,  14u,  14u,  15u,  15u,  16u,  16u,  17u,  17u,  18u,  18u,  19u,  19u,
     20u,  20u,  21u,  22u,  22u,  23u,  23u,  24u,  25u,  25u,  26u,  26u,  27u,  28u,  28u,  29u,
     30u,  30u,  31u,  32u,  33u,  33u,  34u,  35u,  35u,  36u,  37u,  38u,  39u,  39u,  40u,  41u,
     42u,  43u,  43u,  44u,  45u,  46u,  47u,  48u,  49u,  49u,  50u,  51u,  52u,  53u,  54u,  55u,
     56u,  57u,  58u,  59u,  60u,  61u,  62u,  63u,  64u,  65u,  66u,  67u,  68u,  69u,  70u,  71u,
     73u,  74u,  75u,  76u,  77u,  78u,  79u,  81u,  82u,  83u,  84u,  85u,  87u,  88u,  89u,  90u,
     91u,  93u,  94u,  95u,  97u,  98u,  99u, 100u, 102u, 103u, 105u, 106u, 107u, 109u, 110u, 111u,
    113u, 114u, 116u, 117u, 119u, 120u, 121u, 123u, 124u, 126u, 127u, 129u, 130u, 132u, 133u, 135u,
    137u, 138u, 140u, 141u, 143u, 145u, 146u, 148u, 149u, 151u, 153u, 154u, 156u, 158u, 159u, 161u,
    163u, 165u, 166u, 168u, 170u, 172u, 173u, 175u, 177u, 179u, 181u, 182u, 184u, 186u, 188u, 190u,
    192u, 194u, 196u, 197u, 199u, 201u, 203u, 205u, 207u, 209u, 211u, 213u, 215u, 217u, 219u, 221u,
    223u, 225u, 227u, 229u, 231u, 234u, 236u, 238u, 240u, 242u, 244u, 246u, 248u, 251u, 253u, 255u
};

static uint8_t tri_tent(uint8_t x, uint8_t center, uint8_t half_width)
{
    int16_t dist = (int16_t)x - (int16_t)center;
    if (dist < 0) {
        dist = -dist;
    }
    if (dist >= (int16_t)half_width) {
        return 0u;
    }
    int16_t val = 255 - ((dist * 255) / (int16_t)half_width);
    return (uint8_t)val;
}

static void pwm_init(void)
{
    /* PD6 (OC0A=Red), PD5 (OC0B=Green), PB1 (OC1A=Blue) as outputs */
    DDRD |= (1u << PD6) | (1u << PD5);
    DDRB |= (1u << PB1);

    /* Timer0: 8-bit Fast PWM mode 3, non-inverting OC0A & OC0B, prescaler = 1 (62.5 kHz) */
    TCCR0A = (1u << COM0A1) | (1u << COM0B1) | (1u << WGM01) | (1u << WGM00);
    TCCR0B = (1u << CS00);
    OCR0A = 0u;
    OCR0B = 0u;

    /* Timer1: 8-bit Fast PWM mode 5 (TOP=255), non-inverting OC1A, prescaler = 1 (62.5 kHz) */
    TCCR1A = (1u << COM1A1) | (1u << WGM10);
    TCCR1B = (1u << WGM12) | (1u << CS10);
    OCR1A = 0u;
}

static void adc_init(void)
{
    ADMUX = (1u << REFS0);
    ADCSRA = (1u << ADEN) | (1u << ADPS2); /* prescaler 16 -> 1 MHz ADC clock */
    ADCSRB = 0x00u;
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
    pwm_init();
    adc_init();

    for (;;) {
        uint8_t hue = (uint8_t)(adc_read_ch0() >> 2); /* 0..255 from 10-bit ADC */

        /* Smooth overlapping R -> G -> B color wheel with peaks at 2ms, 5ms, 8.5ms */
        uint8_t r_lin = tri_tent(hue,  51u, 64u);
        uint8_t g_lin = tri_tent(hue, 128u, 64u);
        uint8_t b_lin = tri_tent(hue, 217u, 64u);

        OCR0A = pgm_read_byte(&gamma22[r_lin]); /* Red   (PD6 / do30) */
        OCR0B = pgm_read_byte(&gamma22[g_lin]); /* Green (PD5 / do29) */
        OCR1A = pgm_read_byte(&gamma22[b_lin]); /* Blue  (PB1 / do9)  */
    }

    return 0;
}
