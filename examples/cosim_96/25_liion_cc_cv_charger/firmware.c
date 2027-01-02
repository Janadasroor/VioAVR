/*
 * 1S Li-Ion 4.2V Buck CC/CV Battery Charger with Pre-Charge (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 25
 *
 * Outputs:
 *   - PB1 (OC1A, do9): 40 kHz buck PWM (Timer1 Mode 10, TOP = ICR1 = 200)
 *   - PB0 (do8):       CV-mode indicator (LOW = Pre-charge/CC, HIGH = CV)
 * Inputs:
 *   - ADC0 (PC0):      V_batt directly (4.20 V -> 860 counts @ AVcc = 5.0 V)
 *   - ADC1 (PC1):      I_chg (5x 0.2 ohm shunt = 1.0 V/A; 1.0 A -> 205 counts)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP     200U    /* 16 MHz / (2 * 200) = 40 kHz phase-correct PWM */
#define MIN_DUTY    0U
#define MAX_DUTY    140U    /* 70% max duty cycle */
#define INIT_DUTY   36L     /* Soft initial duty to avoid overshoot on 2 mF cell */

#define V_PRE_MAX   614U    /* 3.00 V pre-charge threshold */
#define V_CV_REF    860L    /* 4.20 V CV target */
#define I_PRE_REF   41L     /* 0.20 A pre-charge current target */
#define I_CC_REF    205L    /* 1.00 A CC current target */

/* Q8 fixed-point PI gains */
#define PI_SCALE    256L
#define PI_SHIFT    8
#define INTEG_MIN   ((int32_t)MIN_DUTY * PI_SCALE)
#define INTEG_MAX   ((int32_t)MAX_DUTY * PI_SCALE)

#define KP_CC       8L      /* CC loop proportional gain (Q8) */
#define KI_CC       2L      /* CC loop integral gain (Q8) */
#define KP_CV       8L      /* CV loop proportional gain (Q8) */
#define KI_CV       2L      /* CV loop integral gain (Q8) */

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB0 (CV mode LED), PB1 (OC1A PWM) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1), prescaler = 1 -> 40 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = (uint16_t)INIT_DUTY;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    uint8_t cv_mode = 0U;
    int32_t pi_integ = INIT_DUTY * PI_SCALE;
    hw_init();

    for (;;) {
        uint16_t v_adc = adc_read(0U);
        uint16_t i_adc = adc_read(1U);

        /* Latch CV mode when terminal voltage reaches 4.20 V */
        if (!cv_mode && v_adc >= (uint16_t)V_CV_REF) {
            cv_mode = 1U;
            pi_integ = 70L * PI_SCALE;     /* Bumpless CV handoff (~4.20 V / 12 V) */
            PORTB |= (uint8_t)(1U << PB0); /* Assert CV-mode indicator */
        }

        if (cv_mode && v_adc >= (uint16_t)V_CV_REF) {
            OCR1A = 0U;                    /* Do not overcharge cell past 4.20 V */
            continue;
        }

        int32_t err;
        int32_t kp;
        int32_t ki;

        if (!cv_mode) {
            int32_t i_ref = (v_adc < V_PRE_MAX) ? I_PRE_REF : I_CC_REF;
            err = i_ref - (int32_t)i_adc;
            kp  = KP_CC;
            ki  = KI_CC;
        } else {
            err = V_CV_REF - (int32_t)v_adc;
            kp  = KP_CV;
            ki  = KI_CV;
        }

        int32_t new_integ = pi_integ + (err * ki);
        if (new_integ < INTEG_MIN) {
            new_integ = INTEG_MIN;
        } else if (new_integ > INTEG_MAX) {
            new_integ = INTEG_MAX;
        }

        int32_t duty = ((err * kp) + new_integ) >> PI_SHIFT;

        /* Conditional anti-windup */
        uint8_t sat_high = (duty > (int32_t)MAX_DUTY) && (err > 0);
        uint8_t sat_low  = (duty < (int32_t)MIN_DUTY) && (err < 0);
        if (!sat_high && !sat_low) {
            pi_integ = new_integ;
        }

        if (duty < (int32_t)MIN_DUTY) {
            duty = (int32_t)MIN_DUTY;
        } else if (duty > (int32_t)MAX_DUTY) {
            duty = (int32_t)MAX_DUTY;
        }

        OCR1A = (uint16_t)duty;
    }
}
