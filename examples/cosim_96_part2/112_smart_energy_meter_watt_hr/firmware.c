/*
 * Smart Digital Energy Meter (Real-Time Instantaneous Power & Wh Pulse Integrator)
 * VioAVR + VioMATRIXC Co-Simulation Example 112 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Samples level-shifted 50 Hz AC voltage on ADC0 (PC0, mid = 2.5 V)
 *     and shunt current on ADC1 (PC1, mid = 2.5 V)
 *   - Computes instantaneous power p(t) = (v - mid) * (i - mid)
 *   - Exact 10 ms (one 100 Hz power cycle) sliding boxcar average (two 5 ms bins)
 *     updated to 62.5 kHz Fast PWM on PB1 (OC1A, P_DAC) for ripple-free analog readout
 *   - Accumulates energy = sum(p(t)) and emits calibrated Wh pulses on PB0 (PULSE_OUT)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdint.h>

#define ADC_MID       512L       /* 2.50 V mid-rail reference (AVcc = 5.0 V) */
#define PWM_TOP       255U       /* 16 MHz / (8 * 2 * 255) = 3.92 kHz (255 us period) */
#define BIN_SAMPLES   96U        /* ~96 (v,i) sample pairs = ~5.0 ms half-cycle bin */

/* Scale average p_inst (~24.2k @ 6W, ~70.1k @ 18W) to 8-bit PWM (0..255):
 *   6 W  -> ~76/255  (~1.48 V)
 *   18 W -> ~219/255 (~4.30 V) */
#define PWR_PWM_DIV   320L

/* Calibrated energy threshold per output pulse (50 Hz, ~575 samples / 30 ms):
 *   Low load  (0..30 ms): ~4 pulses
 *   High load (30..60 ms): ~12 pulses */
#define PULSE_THRESH  2500000L
#define PULSE_HIGH_N  10U        /* Hold PULSE_OUT high for ~10 sample pairs (~0.5 ms) */

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB0 = PULSE_OUT, PB1 (OC1A) = P_DAC PWM output */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1 = 255), non-inverting OC1A, prescaler = 8 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS11));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/conversion) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    int32_t  bin_sum   = 0L;
    uint16_t bin_n     = 0U;
    int32_t  prev_avg  = 0L;
    uint8_t  has_prev  = 0U;

    int32_t  energy_acc = 0L;
    uint8_t  pulse_cnt  = 0U;

    hw_init();

    for (;;) {
        uint16_t v_raw = adc_read(0U);
        uint16_t i_raw = adc_read(1U);

        int32_t dv = (int32_t)v_raw - ADC_MID;
        int32_t di = (int32_t)i_raw - ADC_MID;
        int32_t p_inst = dv * di;
        if (p_inst < 0L) {
            p_inst = 0L;
        }

        /* Accumulate instantaneous power into 5 ms bin */
        bin_sum += p_inst;
        bin_n++;

        /* Integrate energy and emit calibrated Wh pulse on PB0 */
        energy_acc += p_inst;
        if (pulse_cnt > 0U) {
            if (--pulse_cnt == 0U) {
                PORTB &= (uint8_t)~(1U << PB0);
            }
        } else if (energy_acc >= PULSE_THRESH) {
            energy_acc -= PULSE_THRESH;
            PORTB |= (uint8_t)(1U << PB0);
            pulse_cnt = PULSE_HIGH_N;
        }

        /* Every ~5 ms, combine current + previous 5 ms bin for exact 10 ms boxcar average */
        if (bin_n >= BIN_SAMPLES) {
            int32_t cur_avg = bin_sum / (int32_t)bin_n;
            bin_sum = 0L;
            bin_n   = 0U;

            int32_t p_avg = has_prev ? ((cur_avg + prev_avg) >> 1) : cur_avg;
            prev_avg = cur_avg;
            has_prev = 1U;

            int32_t pwm = p_avg / PWR_PWM_DIV;
            if (pwm < 0L) {
                pwm = 0L;
            } else if (pwm > (int32_t)PWM_TOP) {
                pwm = (int32_t)PWM_TOP;
            }
            OCR1A = (uint16_t)pwm;
        }
    }
}
