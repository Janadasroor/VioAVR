#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Closed-Loop Audio Automatic Gain Control (AGC) / Dynamic Range Compressor
 * ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 319 -> 50 kHz) on PB1 (OC1A, do9)
 *   feeds an RC filter producing V_ctrl (0..5 V) for the linear VCA.
 * - ADC0 (PC0, ch16) samples the full-wave envelope detector output (V_env).
 * - Target envelope: 1.00 Vpk -> 205 ADC counts (AVcc = 5.0 V).
 * - Asymmetric attack / release control holds V_out near 1.0 Vpk (0.707 Vrms)
 *   across a 4x (+12 dB) audio input step (0.5 Vpk -> 2.0 Vpk).
 */

#define PWM_TOP     319
#define DUTY_MIN    16
#define DUTY_MAX    300
#define DUTY_INIT   192     /* ~3.0 V -> gain ~2.0 (matches 0.5 Vpk quiet input) */

#define TARGET_ADC  205     /* 1.00 V / 5.00 V * 1024 */
#define DEADBAND    4

static void hw_init(void) {
    DDRB |= (1 << PB1);
    ICR1  = PWM_TOP;
    OCR1A = DUTY_INIT;

    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13)  | (1 << WGM12) | (1 << CS10);

    /* AVcc reference (5.0V), ADC0 (PC0), prescaler 64 -> 250 kHz (~52 us/sample) */
    ADMUX  = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    hw_init();

    int32_t gain_q8 = (int32_t)DUTY_INIT << 8;

    while (1) {
        int32_t env = (int32_t)adc_read();
        int32_t err = (int32_t)TARGET_ADC - env;

        if (err < -DEADBAND) {
            /* Fast attack: reduce gain quickly on loud transients */
            gain_q8 += err * 12L;
        } else if (err > DEADBAND) {
            /* Controlled release: restore gain smoothly in quiet segments */
            gain_q8 += err * 5L;
        }

        int32_t g_min = (int32_t)DUTY_MIN << 8;
        int32_t g_max = (int32_t)DUTY_MAX << 8;
        if (gain_q8 < g_min) {
            gain_q8 = g_min;
        } else if (gain_q8 > g_max) {
            gain_q8 = g_max;
        }

        OCR1A = (uint16_t)(gain_q8 >> 8);
    }

    return 0;
}
