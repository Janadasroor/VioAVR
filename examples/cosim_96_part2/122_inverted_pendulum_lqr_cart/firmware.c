#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Inverted Pendulum Cart-Pole Digital PD/LQR Upright Stabilizer
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 255): 62.5 kHz H-bridge PWM
 *     PB1 (OC1A / do9)  : U_POS (positive cart force)
 *     PB2 (OC1B / do10) : U_NEG (negative cart force)
 * - ADC0 (PC0, ch 16)   : Pendulum angle theta (2.5 V = 0 rad upright, 512 counts)
 * - ADC1 (PC1, ch 17)   : Angular velocity omega (2.5 V = 0 rad/s, 512 counts)
 *
 * Full-state feedback law: u = Kp * theta_err + Kd * omega_err
 * Catches initial tilt (theta0 = +0.15 V) and rejects bump impulse at t = 12 ms.
 */

#define PWM_TOP     255U
#define CENTER_ADC  512

/* Q8 fixed-point LQR/PD gains (PWM counts per ADC count, scaled by 256) */
#define KP_Q8       1280
#define KD_Q8       160

static void pwm_init(void) {
    DDRB |= (1 << PB1) | (1 << PB2);
    ICR1 = PWM_TOP;
    OCR1A = 0;
    OCR1B = 0;
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (1 << REFS0) | (ch & 0x0F);
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

int main(void) {
    pwm_init();
    adc_init();

    while (1) {
        int32_t theta_err = (int32_t)adc_read(0) - CENTER_ADC;
        int32_t omega_err = (int32_t)adc_read(1) - CENTER_ADC;

        int32_t u = ((KP_Q8 * theta_err) + (KD_Q8 * omega_err)) >> 8;

        if (u > (int32_t)PWM_TOP) {
            u = (int32_t)PWM_TOP;
        } else if (u < -(int32_t)PWM_TOP) {
            u = -(int32_t)PWM_TOP;
        }

        if (u >= 0) {
            OCR1A = (uint16_t)u;
            OCR1B = 0;
        } else {
            OCR1A = 0;
            OCR1B = (uint16_t)(-u);
        }
    }

    return 0;
}
