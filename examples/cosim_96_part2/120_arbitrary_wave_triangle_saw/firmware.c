/*
 * DDS Function Generator: Mode-Switched Sine, Triangle & Sawtooth Synthesizer
 * via 6-Bit R-2R Ladder DAC (PB0..PB5)
 * VioAVR + VioMATRIXC Co-Simulation Example 120 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 CTC Mode 4 @ 40.0 kHz exact DDS sample rate (OCR1A = 399, prescaler = 1)
 *   - 16-bit phase accumulator (PHASE_INC = 819 -> 499.88 Hz output)
 *   - 6-bit R-2R ladder output on PB0..PB5 (do8..do13, values 0..63)
 *   - ADC0 (PC0) mode-select input:
 *       < 1.5 V (ADC < 307):        Mode 0 = 500 Hz Sine
 *       1.5..3.5 V (307 <= < 717):  Mode 1 = 500 Hz Triangle
 *       >= 3.5 V (ADC >= 717):      Mode 2 = 500 Hz Sawtooth
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define SAMPLE_OCR   399U   /* 16 MHz / (1 * (399 + 1)) = 40.0 kHz */
#define PHASE_INC    819U   /* 40000 * 819 / 65536 = 499.88 Hz */

#define MODE_SINE_TH 307U   /* 1.50 V @ AVcc = 5.0 V */
#define MODE_TRI_TH  717U   /* 3.50 V @ AVcc = 5.0 V */

static const uint8_t sine_lut[64] = {
    32U, 35U, 38U, 41U, 44U, 46U, 49U, 51U,
    54U, 56U, 58U, 59U, 61U, 62U, 62U, 63U,
    63U, 63U, 62U, 62U, 61U, 59U, 58U, 56U,
    54U, 51U, 49U, 46U, 44U, 41U, 38U, 35U,
    32U, 28U, 25U, 22U, 19U, 17U, 14U, 12U,
     9U,  7U,  5U,  4U,  2U,  1U,  1U,  0U,
     0U,  0U,  1U,  1U,  2U,  4U,  5U,  7U,
     9U, 12U, 14U, 17U, 19U, 22U, 25U, 28U
};

static volatile uint16_t dds_phase = 0U;
static volatile uint8_t  wave_mode = 0U; /* 0 = sine, 1 = triangle, 2 = sawtooth */

ISR(TIMER1_COMPA_vect) {
    uint16_t p = dds_phase + PHASE_INC;
    dds_phase = p;

    uint8_t idx = (uint8_t)(p >> 10); /* Top 6 bits: 0..63 */
    uint8_t val;

    if (wave_mode == 0U) {
        val = sine_lut[idx];
    } else if (wave_mode == 1U) {
        /* Symmetric 6-bit triangle wave spanning 0..62 */
        val = (idx < 32U) ? (uint8_t)(idx << 1) : (uint8_t)((63U - idx) << 1);
    } else {
        /* Linear 6-bit sawtooth ramp spanning 0..63 */
        val = idx;
    }

    PORTB = (uint8_t)(val & 0x3FU);
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB0..PB5 drive 6-bit R-2R ladder DAC */
    DDRB  = 0x3FU;
    PORTB = 32U; /* Start at mid-scale (~2.5 V) */

    /* Timer1: CTC Mode 4 (TOP = OCR1A = 399), prescaler = 1 -> 40.0 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    OCR1A  = SAMPLE_OCR;
    TCCR1B = (uint8_t)((1U << WGM12) | (1U << CS10));
    TIMSK1 = (uint8_t)(1U << OCIE1A);

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    hw_init();
    sei();

    for (;;) {
        uint16_t v_mode = adc_read_ch0();
        if (v_mode < MODE_SINE_TH) {
            wave_mode = 0U;
        } else if (v_mode < MODE_TRI_TH) {
            wave_mode = 1U;
        } else {
            wave_mode = 2U;
        }
    }
}
