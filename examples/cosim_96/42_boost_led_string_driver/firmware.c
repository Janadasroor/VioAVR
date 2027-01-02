#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/* 62.5 kHz 8-bit Fast PWM on PB1 (OC1A): Mode 5, prescaler=1 -> TOP = 255 */
#define PWM_MAX_DUTY        192U    /* 75% max duty cycle */
#define PWM_MIN_DUTY        0U

/*
 * ADC Scaling (AVcc = 5.0V, 10-bit):
 *   ADC0 (PC0): 10 ohm current-sense voltage (100 mA -> 1.00 V -> 205 counts)
 *   ADC1 (PC1): V_out / 8 divider (30.0 V OVP -> 3.75 V -> 768 counts)
 */
#define I_LED_TARGET_ADC    205
#define V_OVP_ADC           768
#define V_OVP_RELEASE_ADC   700     /* ~27.3 V hysteresis release */

/* Q8 fixed-point PI gains for DCM boost current regulation */
#define KP_Q8               48
#define KI_Q8               12
#define INT_MAX_Q8          ((int32_t)PWM_MAX_DUTY << 8)
#define INT_MIN_Q8          ((int32_t)PWM_MIN_DUTY << 8)

static void pwm_init(void) {
    DDRB |= (1U << PB1);
    /* Timer1 Mode 5: Fast PWM 8-bit (WGM12=1, WGM10=1), non-inverting OC1A, prescaler=1 */
    OCR1A = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM10));
    TCCR1B = (uint8_t)((1U << WGM12) | (1U << CS10));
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
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    int32_t integrator_q8 = (48L << 8); /* gentle soft-start bias */
    uint8_t ovp_tripped = 0U;

    pwm_init();
    adc_init();

    while (1) {
        int32_t i_adc = (int32_t)adc_read(0U); /* LED string current sense */
        int32_t v_adc = (int32_t)adc_read(1U); /* Output OVP sense (V_out / 8) */

        /* Open-LED Over-Voltage Protection with hysteresis */
        if (v_adc >= V_OVP_ADC) {
            ovp_tripped = 1U;
            integrator_q8 = 0;
            OCR1A = 0U;
            continue;
        } else if (ovp_tripped && v_adc <= V_OVP_RELEASE_ADC) {
            ovp_tripped = 0U;
        }

        if (ovp_tripped) {
            OCR1A = 0U;
            continue;
        }

        int32_t err = (int32_t)I_LED_TARGET_ADC - i_adc;
        integrator_q8 += err * (int32_t)KI_Q8;

        if (integrator_q8 > INT_MAX_Q8) {
            integrator_q8 = INT_MAX_Q8;
        } else if (integrator_q8 < INT_MIN_Q8) {
            integrator_q8 = INT_MIN_Q8;
        }

        int32_t duty = ((err * (int32_t)KP_Q8) + integrator_q8) >> 8;
        if (duty < (int32_t)PWM_MIN_DUTY) {
            duty = (int32_t)PWM_MIN_DUTY;
        } else if (duty > (int32_t)PWM_MAX_DUTY) {
            duty = (int32_t)PWM_MAX_DUTY;
        }

        OCR1A = (uint8_t)duty;
    }

    return 0;
}
