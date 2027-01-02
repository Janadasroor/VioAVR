/*
 * Real-Time 8-Tap Digital FIR Low-Pass Noise Filter
 * VioAVR + VioMATRIXC Co-Simulation Example 143 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer2 CTC ISR @ EXACT 4.000 kHz (prescaler = 32 -> 500 kHz, OCR2A = 124)
 *   - ADC0 (PC0, channel=16): samples 100 Hz signal + 2.0 kHz noise (centered at 2.5V)
 *   - 8-tap symmetric integer FIR low-pass filter: h = [1, 2, 4, 5, 5, 4, 2, 1] / 24
 *       Unity gain at DC, ~0.978 at 100 Hz, theoretical null at 2 kHz (fs/2)
 *   - Timer1 Mode 14 Fast PWM (ICR1 = 255, prescaler = 1 -> 62.5 kHz) on PB1 (OC1A / do9)
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP     399U    /* 16 MHz / (8 * 400) = 5.0 kHz Fast PWM (200 us period) */
#define FIR_TAPS    8U

static const uint16_t fir_coeff[FIR_TAPS] = { 1U, 2U, 4U, 5U, 5U, 4U, 2U, 1U };
static uint16_t x_buf[FIR_TAPS] = { 512U, 512U, 512U, 512U, 512U, 512U, 512U, 512U };
static uint8_t  buf_idx = 0U;

static volatile uint8_t sample_tick = 0U;

/* Exact 4.000 kHz sample timer interrupt */
ISR(TIMER2_COMPA_vect) {
    sample_tick = 1U;
}

static void hw_init(void) {
    /* PB1 (OC1A PWM DAC, do9) as output */
    DDRB  = (uint8_t)(1U << PB1);
    PORTB = 0U;

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1 = 399, non-inverting OC1A, prescaler = 8 (5 kHz) */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 200U; /* Mid-scale 2.50 V initial output */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS11));

    /* Timer2 CTC: prescaler = 32 (CS21|CS20), OCR2A = 124 -> 16 MHz / (32 * 125) = 4000 Hz */
    TCCR2A = (uint8_t)(1U << WGM21);
    TCCR2B = (uint8_t)((1U << CS21) | (1U << CS20));
    OCR2A  = 124U;
    TIMSK2 = (uint8_t)(1U << OCIE2A);

    /* ADC0 (PC0): AVcc ref (5.0V), prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    hw_init();
    sei();

    for (;;) {
        if (sample_tick) {
            sample_tick = 0U;

            x_buf[buf_idx] = adc_read_ch0();

            /* Compute 8-tap symmetric FIR convolution */
            uint32_t acc = 0UL;
            uint8_t idx = buf_idx;
            for (uint8_t k = 0U; k < FIR_TAPS; k++) {
                acc += (uint32_t)x_buf[idx] * (uint32_t)fir_coeff[k];
                idx = (idx == 0U) ? (FIR_TAPS - 1U) : (idx - 1U);
            }

            buf_idx++;
            if (buf_idx >= FIR_TAPS) {
                buf_idx = 0U;
            }

            /* Normalize by 24 (sum of weights) and scale 10-bit (0..1023) -> 0..399 PWM */
            uint16_t y_10b = (uint16_t)(acc / 24UL);
            uint16_t pwm_out = (uint16_t)(((uint32_t)y_10b * 400UL) >> 10);
            if (pwm_out > PWM_TOP) {
                pwm_out = PWM_TOP;
            }
            OCR1A = pwm_out;
        }
    }

    return 0;
}
