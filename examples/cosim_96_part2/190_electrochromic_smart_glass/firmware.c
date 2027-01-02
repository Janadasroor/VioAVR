#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Electrochromic Smart-Tint Window Driver (Bipolar +/-1.5V H-Bridge)
 * ATmega328P @ 16 MHz
 *
 * - PB1 (OC1A, do9)  : TINT_DRV  (positive polarity PWM, 62.5 kHz)
 * - PB2 (OC1B, do10) : CLEAR_DRV (negative polarity PWM, 62.5 kHz)
 * - ADC0 (PC0, channel=16) : Level-shifted panel voltage 2.5V + 0.5 * V_ec
 * - ADC1 (PC1, channel=17) : Sun glare sensor v_glare (4.0V bright -> 1.0V overcast)
 *
 * Regulation targets:
 *   Bright sun (v_glare > 2.5V) : V_ec = +1.50V (dark tint,  ADC0 = 666)
 *   Overcast   (v_glare <= 2.5V): V_ec = -1.00V (clear,      ADC0 = 410)
 */

#define PWM_TOP           255U    /* 16 MHz / 256 = 62.5 kHz Fast PWM */
#define GLARE_THRESH_ADC  512U    /* 2.50 V glare decision threshold */
#define TARGET_TINT_ADC   666L    /* 2.5 + 0.5 * (+1.50V) = 3.25V */
#define TARGET_CLEAR_ADC  410L    /* 2.5 + 0.5 * (-1.00V) = 2.00V */

#define PI_SCALE          16L
#define INT_MAX_SUM       (255L * PI_SCALE)
#define INT_MIN_SUM       (-255L * PI_SCALE)

static void pwm_init(void) {
    DDRB |= (1 << PB1) | (1 << PB2);
    ICR1 = PWM_TOP;
    OCR1A = 0U;
    OCR1B = 0U;
    /* Fast PWM Mode 14 (ICR1 TOP), non-inverting on both OC1A and OC1B */
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Prescaler 32 -> 500 kHz ADC clock (~26 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
    DIDR0 = (1 << ADC0D) | (1 << ADC1D);
}

static uint16_t adc_read_ch(uint8_t ch) {
    ADMUX = (uint8_t)((1 << REFS0) | (ch & 0x07U));
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    int32_t integrator = 0L;

    pwm_init();
    adc_init();

    while (1) {
        uint16_t fb_adc = adc_read_ch(0U);
        uint16_t glare_adc = adc_read_ch(1U);

        int32_t target = (glare_adc > GLARE_THRESH_ADC) ? TARGET_TINT_ADC : TARGET_CLEAR_ADC;
        int32_t err = target - (int32_t)fb_adc;

        /* Fixed-point PI update with symmetric anti-windup clamping */
        int32_t next_integrator = integrator + (err * 2L);
        if (next_integrator > INT_MAX_SUM) {
            next_integrator = INT_MAX_SUM;
        } else if (next_integrator < INT_MIN_SUM) {
            next_integrator = INT_MIN_SUM;
        }
        integrator = next_integrator;

        int32_t cmd = (err * 2L) + (integrator / PI_SCALE);
        if (cmd > (int32_t)PWM_TOP) {
            cmd = (int32_t)PWM_TOP;
        } else if (cmd < -(int32_t)PWM_TOP) {
            cmd = -(int32_t)PWM_TOP;
        }

        if (cmd >= 0L) {
            OCR1A = (uint16_t)cmd;
            OCR1B = 0U;
        } else {
            OCR1A = 0U;
            OCR1B = (uint16_t)(-cmd);
        }
    }

    return 0;
}
