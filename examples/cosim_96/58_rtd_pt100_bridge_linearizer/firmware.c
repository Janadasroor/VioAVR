#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Inverse Callendar-Van Dusen linearization for PT100 (IEC 60751, T >= 0 C):
 *   R(T) = 100 * (1 + A*T + B*T^2), A = 3.9083e-3, B = -5.775e-7
 *   with r = (R/R0) - 1 = V_amp / 2.5 = raw / 512.0:
 *     T(raw) ≈ 0.499738 * raw + 3.6907e-5 * raw^2   [degC]
 *
 * PWM DAC (Timer1 Mode 14, 10 kHz, TOP = 1599, 5.0 V FS -> 20 mV/degC):
 *   duty = T * (0.020 / 5.0) * 1600 = T * 6.4
 *   0 C -> 0 (0.00 V), 100 C -> 640 (2.00 V), 200 C -> 1280 (4.00 V)
 *   In Q16 fixed-point:
 *     T_q8 = (raw * 128UL) + ((raw * raw * 5UL) >> 9)  [exact to <0.4 C]
 *     duty = (T_q8 * 64UL + 1280UL) / 2560UL -> simplify:
 *     duty = (raw * 209599UL + ((raw * raw * 31UL) >> 1) + 32768UL) >> 16
 */
#define PWM_TOP 1599U

static void pwm_init(void) {
    DDRB |= (1U << PB1);
    ICR1 = PWM_TOP;
    OCR1A = 0U;
    /* Timer1 Mode 14: Fast PWM, TOP=ICR1 (10 kHz @ 16 MHz), non-inverting OC1A */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    /* Prescaler = 32 (500 kHz ADC clock @ 16 MHz) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    pwm_init();
    adc_init();

    while (1) {
        uint32_t raw = (uint32_t)adc_read0();

        /* Fixed-point inverse Callendar-Van Dusen -> 20 mV/degC duty (1600 FS) */
        uint32_t term1 = raw * 209599UL;
        uint32_t term2 = (raw * raw * 31UL) >> 1;
        uint32_t duty  = (term1 + term2 + 32768UL) >> 16;

        if (duty > (uint32_t)PWM_TOP) {
            duty = (uint32_t)PWM_TOP;
        }
        OCR1A = (uint16_t)duty;
    }

    return 0;
}
