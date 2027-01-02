/*
 * 4-Segment Logarithmic Audio VU Meter with Peak-Hold LED Bar Graph
 * Target: ATmega328P @ 16 MHz
 *
 * - ADC0 (PC0, channel=16, AVCC=5.0V) samples fast-attack/slow-decay
 *   precision-rectified audio envelope:
 *     Quiet   (0.4 Vpk) -> ~82 counts  -> 1 LED  (PB0: -18 dB)
 *     Nominal (1.8 Vpk) -> ~368 counts -> 3 LEDs (PB0..PB2: -18, -9, -3 dB)
 *     Clip    (4.2 Vpk) -> ~859 counts -> 4 LEDs (PB0..PB3: + 0 dB CLIP)
 * - Software peak-hold detector with timed decay keeps highest bar active
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/* Logarithmic-style bar thresholds on 5.0V AVCC 10-bit ADC */
#define TH_DB_M18       51U      /* ~0.25V (-18 dB) */
#define TH_DB_M9        220U     /* ~1.08V (-9 dB)  */
#define TH_DB_M3        340U     /* ~1.66V (-3 dB)  */
#define TH_DB_CLIP      750U     /* ~3.67V (0 dB CLIP) */

#define PEAK_HOLD_TICKS 16U
#define PEAK_DECAY_STEP 16U

static volatile uint16_t peak_val  = 0U;
static volatile uint8_t  hold_cnt  = 0U;

ISR(ADC_vect)
{
    uint16_t sample = ADC;
    uint16_t pk = peak_val;

    if (sample >= pk) {
        pk = sample;
        hold_cnt = PEAK_HOLD_TICKS;
    } else if (hold_cnt > 0U) {
        hold_cnt--;
    } else if (pk > PEAK_DECAY_STEP) {
        pk = (uint16_t)(pk - PEAK_DECAY_STEP);
    } else {
        pk = 0U;
    }
    peak_val = pk;

    uint8_t bar = 0U;
    if (pk >= TH_DB_M18)  bar |= (1U << PB0);
    if (pk >= TH_DB_M9)   bar |= (1U << PB1);
    if (pk >= TH_DB_M3)   bar |= (1U << PB2);
    if (pk >= TH_DB_CLIP) bar |= (1U << PB3);

    PORTB = (uint8_t)((PORTB & 0xF0U) | bar);

    ADCSRA |= (1U << ADSC);
}

static void io_init(void)
{
    /* PB0..PB3 = 4-segment LED bar graph outputs */
    DDRB |= (1U << PB0) | (1U << PB1) | (1U << PB2) | (1U << PB3);
    PORTB &= 0xF0U;
}

static void adc_init(void)
{
    ADMUX  = (1U << REFS0);            /* AVCC ref (5.0V), ADC0 */
    DIDR0  = (1U << ADC0D);
    /* Prescaler = 64 (250 kHz -> ~52 us/sample) */
    ADCSRA = (1U << ADEN) | (1U << ADIE) | (1U << ADPS2) | (1U << ADPS1);
    ADCSRA |= (1U << ADSC);
}

int main(void)
{
    io_init();
    adc_init();
    sei();

    for (;;) {
        /* VU metering and peak-hold run in ADC_vect ISR */
    }
}
