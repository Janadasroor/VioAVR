/*
 * Studio Audio Noise Gate & Squelch
 * (Hysteretic Envelope Detector + Series Mute Switch)
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Audio input:
 *   0..6 ms, 14..20 ms: 50 mVpk @ 5 kHz background hiss
 *   6..14 ms:           1.0 Vpk @ 500 Hz vocal burst
 *
 * ADC0 (PC0 / channel 16): Rectified audio envelope v_env.
 * PB0 (do8): GATE_OPEN (controls series analog mute switch).
 * Opens swiftly on vocal burst, holds briefly during pauses, and cleanly
 * mutes again after speech ends.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define THR_OPEN        160      /* ~0.78 V -> open gate immediately */
#define THR_CLOSE       80       /* ~0.39 V -> close after hold expires */
#define HOLD_SAMPLES    24U      /* ~0.62 ms hold time @ 38.5 kS/s */

static volatile uint8_t g_gate_open = 0;
static volatile uint8_t g_hold_cnt = 0;

ISR(ADC_vect)
{
    uint16_t env = ADC;

    if (env >= THR_OPEN) {
        g_gate_open = 1U;
        g_hold_cnt = HOLD_SAMPLES;
        PORTB |= (uint8_t)(1U << PB0); /* GATE_OPEN (do8) HIGH */
    } else if (g_gate_open) {
        if (env >= THR_CLOSE) {
            /* Still inside hysteresis band -> refresh hold */
            g_hold_cnt = HOLD_SAMPLES;
        } else if (g_hold_cnt > 0U) {
            g_hold_cnt--;
        } else {
            g_gate_open = 0U;
            PORTB &= (uint8_t)~(1U << PB0); /* Mute gate */
        }
    }
}

static void gpio_init(void)
{
    /* PB0 (GATE_OPEN) starts LOW (muted) */
    PORTB &= (uint8_t)~(1U << PB0);
    DDRB  |= (uint8_t)(1U << PB0);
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
    adc_init();
    sei();

    for (;;) {
        /* Hysteretic noise gate runs in ISR(ADC_vect) */
    }
}
