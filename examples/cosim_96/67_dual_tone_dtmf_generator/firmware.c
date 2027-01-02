#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Example 67: Dual-Tone Multi-Frequency (DTMF) Generator — Key '5'
 * MCU: ATmega328P @ 16 MHz
 *
 * Dual-DDS synthesis at f_s = 62.5 kHz (Timer1 Fast PWM, TOP = 255):
 *   f_low  =  770 Hz  -> phase step = round( 770 * 65536 / 62500) =  807
 *   f_high = 1336 Hz  -> phase step = round(1336 * 65536 / 62500) = 1401
 *
 * Pin mapping:
 *   PB1 (do9, OC1A) : 62.5 kHz Fast PWM mixed dual-tone output
 */

#define DTMF_STEP_LOW   807U
#define DTMF_STEP_HIGH  1401U

/* 64-entry signed sine LUT, amplitude +/-60 so sum stays in [8..248] */
static const int8_t sin_lut[64] = {
      0,   6,  12,  17,  23,  28,  33,  38,
     42,  46,  50,  53,  55,  57,  59,  60,
     60,  60,  59,  57,  55,  53,  50,  46,
     42,  38,  33,  28,  23,  17,  12,   6,
      0,  -6, -12, -17, -23, -28, -33, -38,
    -42, -46, -50, -53, -55, -57, -59, -60,
    -60, -60, -59, -57, -55, -53, -50, -46,
    -42, -38, -33, -28, -23, -17, -12,  -6
};

static volatile uint16_t phase_low = 0;
static volatile uint16_t phase_high = 0;

ISR(TIMER1_OVF_vect)
{
    uint16_t p_lo = phase_low + DTMF_STEP_LOW;
    uint16_t p_hi = phase_high + DTMF_STEP_HIGH;
    phase_low = p_lo;
    phase_high = p_hi;

    int16_t sample = 128 + (int16_t)sin_lut[p_lo >> 10] + (int16_t)sin_lut[p_hi >> 10];
    OCR1A = (uint8_t)sample;
}

int main(void)
{
    /* PB1 (OC1A) output */
    DDRB |= (1 << PB1);

    /* Timer1 Fast PWM mode 14 (TOP = ICR1 = 255), non-inverting OC1A, prescaler = 1 (62.5 kHz) */
    ICR1 = 255;
    OCR1A = 128;
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
    TIMSK1 = (1 << TOIE1);

    sei();

    while (1) {
    }
}
