/*
 * Digital Goertzel / Quadrature Bandpass Tone Detector (1.0 kHz Signal Discrimination)
 * VioAVR + VioMATRIXC Co-Simulation Example 144 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 Mode 10 (TOP = ICR1 = 250, prescaler = 8 -> 4.000 kHz, 250 us period)
 *     serves as BOTH the exact 4.0 kHz ADC0 sample clock AND the MAG_OUT PWM (PB1/OC1A)
 *   - Exact fs/4 (1.0 kHz) sliding N=16 (4.0 ms) Goertzel / quadrature demodulator:
 *       cos[n] = {+1, 0, -1, 0}, sin[n] = {0, +1, 0, -1} (multiplier-free!)
 *   - Rejects 300 Hz out-of-band tone (>20 dB) and locks onto 1.0 kHz target tone
 *   - Outputs:
 *       PB0 (do8, TONE_DET): logic HIGH during 1.0 kHz tone, LOW during 300 Hz tone
 *       PB1 (do9, MAG_OUT):  PWM proportional to detected 1.0 kHz tone magnitude
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP       250U   /* 16 MHz / (8 * 2 * 250) = 4.000 kHz (250 us) */
#define ADC_MID       512L   /* 2.50 V mid-rail reference (AVcc = 5.0 V) */
#define WIN_N         16U    /* 16 samples @ 4 kHz = 4.0 ms (4 exact 1 kHz cycles) */

/* Magnitude scaling: 1.5 Vpk (307 counts) -> mag ~ 2456 -> 2456 / 12 ~ 205/250 (~4.1 V) */
#define MAG_PWM_DIV   12L

/* Detection hysteresis thresholds */
#define DET_ON_TH     1100L
#define DET_OFF_TH    800L

static volatile uint8_t sample_ready = 0U;

ISR(TIMER1_OVF_vect) {
    sample_ready = 1U;
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB0 = TONE_DET, PB1 (OC1A) = MAG_OUT PWM */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1 = 250), prescaler = 8 -> 4.0 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS11));
    TIMSK1 = (uint8_t)(1U << TOIE1);

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/conversion) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static inline int32_t abs_i32(int32_t v) {
    return (v < 0L) ? -v : v;
}

int main(void) {
    int16_t i_buf[WIN_N] = {0};
    int16_t q_buf[WIN_N] = {0};
    int32_t i_sum = 0L;
    int32_t q_sum = 0L;
    uint8_t idx   = 0U;
    uint8_t ph    = 0U; /* 0..3 for fs/4 LO */
    uint8_t det   = 0U;

    hw_init();
    sei();

    for (;;) {
        if (!sample_ready) {
            continue;
        }
        sample_ready = 0U;

        int16_t x = (int16_t)((int32_t)adc_read_ch0() - ADC_MID);

        /* fs/4 quadrature demodulation: cos={+1,0,-1,0}, sin={0,+1,0,-1} */
        int16_t xi = 0;
        int16_t xq = 0;
        switch (ph & 0x03U) {
            case 0U: xi =  x; xq =  0; break;
            case 1U: xi =  0; xq =  x; break;
            case 2U: xi = -x; xq =  0; break;
            default: xi =  0; xq = -x; break;
        }
        ph++;

        /* Sliding 16-sample (4.0 ms) Goertzel DFT bin accumulator */
        i_sum -= (int32_t)i_buf[idx];
        q_sum -= (int32_t)q_buf[idx];
        i_buf[idx] = xi;
        q_buf[idx] = xq;
        i_sum += (int32_t)xi;
        q_sum += (int32_t)xq;
        idx = (uint8_t)((idx + 1U) & (WIN_N - 1U));

        /* Fast alpha-max + beta-min vector magnitude: sqrt(I^2 + Q^2) */
        int32_t ai = abs_i32(i_sum);
        int32_t aq = abs_i32(q_sum);
        int32_t hi = (ai >= aq) ? ai : aq;
        int32_t lo = (ai >= aq) ? aq : ai;
        int32_t mag = hi + (lo >> 1) - (lo >> 3);

        /* Update TONE_DET (PB0) with hysteresis */
        if (!det && (mag >= DET_ON_TH)) {
            det = 1U;
            PORTB |= (uint8_t)(1U << PB0);
        } else if (det && (mag < DET_OFF_TH)) {
            det = 0U;
            PORTB &= (uint8_t)~(1U << PB0);
        }

        /* Update MAG_OUT PWM (PB1/OC1A) */
        int32_t pwm = mag / MAG_PWM_DIV;
        if (pwm < 0L) {
            pwm = 0L;
        } else if (pwm > (int32_t)PWM_TOP) {
            pwm = (int32_t)PWM_TOP;
        }
        OCR1A = (uint16_t)pwm;
    }
}
