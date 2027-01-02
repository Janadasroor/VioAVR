#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/* 40 kHz Fast PWM on PB1 (OC1A): TOP = F_CPU / 40000 - 1 = 399 (400 ticks) */
#define PWM_TOP             399U
#define PWM_MAX_DUTY        360U    /* 90% max duty clamp */
#define PWM_MIN_DUTY        0U

/*
 * ADC Scaling (AVcc = 5.0V, 10-bit):
 *   ADC0 (PC0): V_batt / 4   (30k/10k divider)
 *     14.4V -> 3.60V -> 737 counts (Absorption target / Bulk exit)
 *     13.6V -> 3.40V -> 696 counts (Float target)
 *   ADC1 (PC1): I_chg * 1.0 V/A (0.2 ohm shunt * 5 V/V amp)
 *     1.50A -> 1.50V -> 307 counts (Bulk CC target)
 *     0.35A -> 0.35V ->  72 counts (Absorption -> Float exit)
 */
#define V_ABS_ADC           737
#define V_FLOAT_ADC         696
#define I_BULK_ADC          307
#define I_TAIL_ADC          72

/* Debounce counts to avoid premature transition on switching ripple */
#define BULK_EXIT_CNT       2U
#define ABS_EXIT_CNT        4U

typedef enum {
    STAGE_BULK = 0,
    STAGE_ABSORPTION = 1,
    STAGE_FLOAT = 2
} charge_stage_t;

static void pwm_init(void) {
    /* PB0 (stage bit 0), PB1 (OC1A PWM), PB2 (stage bit 1) as outputs */
    DDRB |= (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2));

    ICR1 = PWM_TOP;
    OCR1A = 200U; /* ~12V initial duty */

    /* Timer1 Mode 14: Fast PWM, TOP=ICR1, non-inverting OC1A, prescaler=1 */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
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

static void set_stage_pins(charge_stage_t stage) {
    if (stage == STAGE_BULK) {
        PORTB = (uint8_t)((PORTB | (1U << PB0)) & ~(1U << PB2));
    } else if (stage == STAGE_ABSORPTION) {
        PORTB = (uint8_t)((PORTB & ~(1U << PB0)) | (1U << PB2));
    } else {
        PORTB |= (uint8_t)((1U << PB0) | (1U << PB2));
    }
}

int main(void) {
    charge_stage_t stage = STAGE_BULK;
    int32_t integrator_q4 = (210L << 4); /* ~12.6V buck feedforward */
    uint8_t bulk_cnt = 0U;
    uint8_t abs_cnt = 0U;

    pwm_init();
    adc_init();
    set_stage_pins(stage);

    while (1) {
        int32_t v_adc = (int32_t)adc_read(0U);
        int32_t i_adc = (int32_t)adc_read(1U);
        int32_t err = 0;

        if (stage == STAGE_BULK) {
            /* Constant current (1.5 A) until battery hits 14.4 V */
            err = (int32_t)I_BULK_ADC - i_adc;
            if (v_adc >= V_ABS_ADC) {
                bulk_cnt++;
                if (bulk_cnt >= BULK_EXIT_CNT) {
                    stage = STAGE_ABSORPTION;
                    set_stage_pins(stage);
                }
            } else {
                bulk_cnt = 0U;
            }
        } else if (stage == STAGE_ABSORPTION) {
            /* Constant voltage (14.4 V) until taper current < 0.35 A */
            err = (int32_t)V_ABS_ADC - v_adc;
            if (i_adc < I_TAIL_ADC) {
                abs_cnt++;
                if (abs_cnt >= ABS_EXIT_CNT) {
                    stage = STAGE_FLOAT;
                    set_stage_pins(stage);
                }
            } else {
                abs_cnt = 0U;
            }
        } else {
            /* Float constant voltage (13.6 V) */
            err = (int32_t)V_FLOAT_ADC - v_adc;
        }

        integrator_q4 += err * 2L;
        if (integrator_q4 > ((int32_t)PWM_MAX_DUTY << 4)) {
            integrator_q4 = ((int32_t)PWM_MAX_DUTY << 4);
        } else if (integrator_q4 < ((int32_t)PWM_MIN_DUTY << 4)) {
            integrator_q4 = ((int32_t)PWM_MIN_DUTY << 4);
        }

        int32_t duty = ((err * 4L) + integrator_q4) >> 4;
        if (duty < (int32_t)PWM_MIN_DUTY) {
            duty = (int32_t)PWM_MIN_DUTY;
        } else if (duty > (int32_t)PWM_MAX_DUTY) {
            duty = (int32_t)PWM_MAX_DUTY;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
