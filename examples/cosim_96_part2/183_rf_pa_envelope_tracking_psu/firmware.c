/*
 * RF Power Amplifier Envelope-Tracking (ET) Dynamic Buck Supply Modulator
 * VioAVR + VioMATRIXC Co-Simulation Example 183 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 Mode 14 Fast PWM (ICR1 = 255, prescaler = 1 -> 62.5 kHz) on PB1 (OC1A / do9)
 *   - ADC1 (PC1, channel=17): baseband RF envelope v_rf_env = 1.5 + 1.0*sin(2*pi*150*t)
 *   - ADC0 (PC0, channel=16): PA drain feedback V_dd_pa / 3.0 (20k / 10k divider)
 *   - Feedforward + low-gain Q8 PI trim tracks V_dd_pa = 3.0 * v_rf_env (1.5V..7.5V)
 *     without exciting the 7.3 kHz LC output filter resonance
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         255U    /* 16 MHz / 256 = 62.5 kHz Fast PWM */

/* Gentle Q8 PI trim around exact feedforward duty */
#define KP_Q8           16L     /* 0.0625 PWM counts / ADC LSB */
#define KI_Q8           2L      /* 0.0078 PWM counts / (ADC LSB * sample) */
#define TRIM_MAX_Q8     ((int32_t)40 * 256L)
#define TRIM_MIN_Q8     (-(int32_t)40 * 256L)

static void hw_init(void) {
    /* PB1 (OC1A buck switch PWM, do9) as output */
    DDRB  = (uint8_t)(1U << PB1);
    PORTB = 0U;

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1 = 255, non-inverting OC1A, prescaler = 1 (62.5 kHz) */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 96U; /* Start at 4.5 V (37.5% of 12 V) */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));

    /* ADC: AVcc ref (5.0V), prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    int32_t integ_q8 = 0L;

    hw_init();

    for (;;) {
        int32_t fb_adc  = (int32_t)adc_read(0U); /* V_dd_pa / 3 */
        int32_t env_adc = (int32_t)adc_read(1U); /* v_rf_env    */

        /* Feedforward slightly below ideal to avoid DCM overshoot */
        int32_t duty_ff = (env_adc * 300L) >> 10;

        /* Low-gain Q8 PI trim compensating diode/inductor/MOSFET drop */
        int32_t err = env_adc - fb_adc;
        integ_q8 += err * KI_Q8;
        if (integ_q8 > TRIM_MAX_Q8) {
            integ_q8 = TRIM_MAX_Q8;
        } else if (integ_q8 < TRIM_MIN_Q8) {
            integ_q8 = TRIM_MIN_Q8;
        }
        int32_t duty_trim = ((err * KP_Q8) + integ_q8) >> 8;

        int32_t duty = duty_ff + duty_trim;
        if (duty < 16L) {
            duty = 16L;
        } else if (duty > (int32_t)PWM_TOP) {
            duty = (int32_t)PWM_TOP;
        }
        OCR1A = (uint16_t)duty;
    }

    return 0;
}
