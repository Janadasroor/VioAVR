#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/* 50 kHz Fast PWM on PB1 (OC1A): TOP = F_CPU / 50000 - 1 = 319 (320 counts) */
#define PWM_TOP             319U
#define PWM_MAX_DUTY        240U    /* 75.0% maximum duty cycle clamp (240 / 320) */
#define PWM_MIN_DUTY        16U     /* 5.0% minimum duty cycle */

/*
 * Feedback divider: 70k / 10k -> Vfb = Vout / 8.
 * With AVcc = 5.0V, 10-bit ADC:
 *   12V -> 1.5V -> 307 counts
 *   24V -> 3.0V -> 614 counts
 */
#define VOUT_TARGET_ADC     614
#define VOUT_START_ADC      307

/*
 * Current sense amp: 0.1 ohm shunt with 10 V/V gain -> 1.0 V/A on ADC1.
 *   3.5 A -> 3.5 V -> 717 counts (overcurrent foldback threshold)
 *   4.5 A -> 4.5 V -> 922 counts (hard foldback limit)
 */
#define I_LIM_SOFT_ADC      717
#define I_LIM_HARD_ADC      922

/* Q8 fixed-point PI gains (scaled by 256) */
#define KP_Q8               140     /* ~0.55 counts/ADC_LSB for damping */
#define KI_Q8               10      /* ~0.039 counts/(ADC_LSB * step) */
#define INT_MAX_Q8          ((int32_t)PWM_MAX_DUTY << 8)
#define INT_MIN_Q8          ((int32_t)PWM_MIN_DUTY << 8)

/* Soft-start: ramp reference from VOUT_START_ADC to VOUT_TARGET_ADC */
#define SOFTSTART_STEP_ADC  16

static void pwm_init(void) {
    /* PB1 (OC1A) as output */
    DDRB |= (1U << PB1);

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1, non-inverting on OC1A, prescaler = 1 */
    ICR1 = PWM_TOP;
    OCR1A = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void adc_init(void) {
    /* Reference = AVcc (5.0V), start on ADC0 (PC0) */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Enable ADC, prescaler = 32 (500 kHz ADC clock @ 16 MHz) */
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
    int16_t v_ref = VOUT_START_ADC;
    int32_t integrator_q8 = ((int32_t)64 << 8); /* ~20% initial bias for smooth ramp */
    uint8_t foldback_limit = PWM_MAX_DUTY;

    pwm_init();
    adc_init();

    while (1) {
        /* Sample output voltage (ADC0 / PC0) and inductor current (ADC1 / PC1) */
        int16_t v_adc = (int16_t)adc_read(0U);
        int16_t i_adc = (int16_t)adc_read(1U);

        /* Soft-start reference ramp */
        if (v_ref < VOUT_TARGET_ADC) {
            v_ref += SOFTSTART_STEP_ADC;
            if (v_ref > VOUT_TARGET_ADC) {
                v_ref = VOUT_TARGET_ADC;
            }
        }

        /* Software overcurrent foldback */
        if (i_adc >= I_LIM_HARD_ADC) {
            foldback_limit = PWM_MIN_DUTY;
            integrator_q8 -= (int32_t)(16 << 8);
        } else if (i_adc > I_LIM_SOFT_ADC) {
            int16_t over = (int16_t)(i_adc - I_LIM_SOFT_ADC);
            int16_t reduced = (int16_t)PWM_MAX_DUTY - over;
            if (reduced < (int16_t)PWM_MIN_DUTY) {
                reduced = (int16_t)PWM_MIN_DUTY;
            }
            foldback_limit = (uint8_t)reduced;
            integrator_q8 -= ((int32_t)over * 64);
        } else if (foldback_limit < PWM_MAX_DUTY) {
            foldback_limit = (uint8_t)(foldback_limit + 4U);
            if (foldback_limit > PWM_MAX_DUTY) {
                foldback_limit = PWM_MAX_DUTY;
            }
        }

        /* Fixed-point PI voltage regulation */
        int32_t error = (int32_t)v_ref - (int32_t)v_adc;
        integrator_q8 += error * (int32_t)KI_Q8;

        if (integrator_q8 > INT_MAX_Q8) {
            integrator_q8 = INT_MAX_Q8;
        } else if (integrator_q8 < INT_MIN_Q8) {
            integrator_q8 = INT_MIN_Q8;
        }

        int32_t duty_q8 = (error * (int32_t)KP_Q8) + integrator_q8;
        int32_t duty = duty_q8 >> 8;

        if (duty < (int32_t)PWM_MIN_DUTY) {
            duty = (int32_t)PWM_MIN_DUTY;
        } else if (duty > (int32_t)foldback_limit) {
            duty = (int32_t)foldback_limit;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
