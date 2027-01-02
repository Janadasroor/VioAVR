#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/* 20 kHz Fast PWM on PB1 (OC1A, Leg A) & PB2 (OC1B, Leg B): TOP = 799 (800 ticks) */
#define PWM_TOP         799U
#define PWM_MID         400
#define U_MAX           360     /* +/-90% effective bipolar duty clamp */

/* Fixed-point PI speed controller (ADC centered at 512 for 0 rad/s, 0.005 V/(rad/s)) */
#define KP_NUM          5
#define KI_NUM          1
#define INT_MAX_VAL     (360L << 4)
#define INT_MIN_VAL     (-360L << 4)

static void pwm_init(void) {
    /* PB1 (OC1A) and PB2 (OC1B) as outputs */
    DDRB |= (uint8_t)((1U << PB1) | (1U << PB2));

    ICR1 = PWM_TOP;
    OCR1A = (uint16_t)PWM_MID;
    OCR1B = (uint16_t)PWM_MID;

    /* Timer1 Mode 14: Fast PWM, TOP=ICR1, non-inverting on both OC1A & OC1B, prescaler=1 */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    /* Prescaler = 32 (500 kHz ADC clock @ 16 MHz) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion */
    }
    return ADC;
}

int main(void) {
    int32_t integrator = 0;

    pwm_init();
    adc_init();

    while (1) {
        int32_t cmd_adc  = (int32_t)adc_read(0U); /* Speed command on ADC0 (PC0) */
        int32_t tach_adc = (int32_t)adc_read(1U); /* Tach feedback on ADC1 (PC1) */

        int32_t err = cmd_adc - tach_adc;
        integrator += err * (int32_t)KI_NUM;

        if (integrator > INT_MAX_VAL) {
            integrator = INT_MAX_VAL;
        } else if (integrator < INT_MIN_VAL) {
            integrator = INT_MIN_VAL;
        }

        int32_t u = (err * (int32_t)KP_NUM) + (integrator >> 4);
        if (u > U_MAX) {
            u = U_MAX;
        } else if (u < -U_MAX) {
            u = -U_MAX;
        }

        /* Complementary bipolar modulation around PWM_MID */
        OCR1A = (uint16_t)(PWM_MID + u);
        OCR1B = (uint16_t)(PWM_MID - u);
    }

    return 0;
}
