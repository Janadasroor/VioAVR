/*
 * BPSK Phase-Reversal Modulator & Coherent Multiplier Demodulator
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * PB0 (do8): TX_BIT (alternates every 2 ms -> 0 deg / 180 deg @ 20 kHz carrier).
 * ADC0 (PC0 / channel 16): Demodulated baseband v_demod (centered at 2.5 V):
 *   Bit 1 -> ~3.88 V (> 3.2 V)
 *   Bit 0 -> ~1.12 V (< 1.8 V)
 * PB1 (do9): Recovered synchronous RX_BIT with Schmitt-trigger hysteresis.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define RX_HIGH_THR   614      /* 3.0 V / 5.0 V * 1024 */
#define RX_LOW_THR    410      /* 2.0 V / 5.0 V * 1024 */

static volatile uint8_t g_ms_cnt = 0;

ISR(TIMER0_COMPA_vect)
{
    uint8_t cnt = (uint8_t)(g_ms_cnt + 1U);
    if (cnt >= 2U) {
        cnt = 0;
        PORTB ^= (uint8_t)(1U << PB0); /* Toggle TX_BIT every 2 ms */
    }
    g_ms_cnt = cnt;
}

ISR(ADC_vect)
{
    int16_t adc = (int16_t)ADC;
    if (adc >= RX_HIGH_THR) {
        PORTB |= (uint8_t)(1U << PB1);  /* Recover RX_BIT = 1 */
    } else if (adc <= RX_LOW_THR) {
        PORTB &= (uint8_t)~(1U << PB1); /* Recover RX_BIT = 0 */
    }
}

static void gpio_init(void)
{
    /* PB0 (TX_BIT) starts HIGH (bit 1), PB1 (RX_BIT) starts LOW */
    PORTB = (uint8_t)((PORTB & ~(1U << PB1)) | (1U << PB0));
    DDRB |= (uint8_t)((1U << PB0) | (1U << PB1));
}

static void timer0_init(void)
{
    /* CTC mode, prescaler = 64 -> 250 kHz; OCR0A = 249 -> 1 ms tick */
    TCCR0A = (uint8_t)(1U << WGM01);
    OCR0A  = 249U;
    TIMSK0 = (uint8_t)(1U << OCIE0A);
    TCCR0B = (uint8_t)((1U << CS01) | (1U << CS00));
}

static void adc_init(void)
{
    /* AVCC (5.0 V) reference, ADC0 (PC0), right-adjusted */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Free-running auto-trigger (ADTS2:0 = 000) */
    ADCSRB = 0;
    /* Prescaler = 32 (500 kHz ADC clock -> 26 us per conversion) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADSC) | (1U << ADATE) |
                       (1U << ADIE) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void)
{
    gpio_init();
    timer0_init();
    adc_init();
    sei();

    for (;;) {
        /* TX modulation & RX symbol recovery run in ISRs */
    }
}
