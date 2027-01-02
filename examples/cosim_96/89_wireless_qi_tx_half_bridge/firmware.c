/*
 * Qi Wireless Power Transfer (WPT) Resonant Half-Bridge TX (125 kHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 89 (ATmega328P @ 16 MHz)
 *
 * Outputs:
 *   - PB1 (OC1A, do9):  High-side 125 kHz phase-correct PWM (non-inverting)
 *   - PB2 (OC1B, do10): Low-side  125 kHz phase-correct PWM (inverting + dead-time)
 *   - PB3 (do11):       Control-loop heartbeat
 * Input:
 *   - ADC0 (PC0):       TX coil current envelope (1.0 V/A; target ~1.0 A peak)
 *
 * Timer1 Mode 10 (TOP = ICR1), f_TX = 16 MHz / (2 * ICR1) = 125 kHz @ ICR1 = 64.
 * Adjusts ICR1 (frequency control) smoothly within [58, 66] to regulate RX power.
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define TX_TOP_NOM    64U    /* 125.0 kHz nominal resonant drive */
#define TX_TOP_MIN    52U    /* ~153.8 kHz (above resonance, lower RX power) */
#define TX_TOP_MAX    66U    /* ~121.2 kHz (near peak resonance) */
#define DEADTIME_HALF 1U     /* 1 tick on each side = 2 ticks (125 ns) dead-time */

#define I_ENV_HIGH    180U   /* Upper envelope threshold */
#define I_ENV_LOW     140U   /* Lower envelope threshold */

static inline void set_tx_top(uint16_t top) {
    if (top < TX_TOP_MIN) {
        top = TX_TOP_MIN;
    } else if (top > TX_TOP_MAX) {
        top = TX_TOP_MAX;
    }
    uint16_t half  = top >> 1;
    uint16_t ocr_a = half - DEADTIME_HALF;
    uint16_t ocr_b = half + DEADTIME_HALF;
    ICR1  = top;
    OCR1A = ocr_a;
    OCR1B = ocr_b;
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB1 (OC1A), PB2 (OC1B), PB3 (heartbeat) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB2) | (1U << PB3));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1), prescaler = 1 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    set_tx_top(TX_TOP_NOM);

    /* Complementary OC1A (non-inverting) / OC1B (inverting) */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    uint16_t top = TX_TOP_NOM;
    hw_init();

    for (;;) {
        uint16_t env = adc_read_ch0();

        /* Above resonance: smaller ICR1 = higher frequency = higher impedance */
        if (env > I_ENV_HIGH && top > TX_TOP_MIN) {
            top--;
            set_tx_top(top);
        } else if (env < I_ENV_LOW && top < TX_TOP_MAX) {
            top++;
            set_tx_top(top);
        }

        PINB = (uint8_t)(1U << PB3); /* Heartbeat */
    }
}
