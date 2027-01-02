#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Solar PV Boost MPPT Controller (Incremental Conductance)
 * ATmega328P @ 16 MHz, 40 kHz Fast PWM on PB1 (OC1A, do9)
 *
 * - ADC0 (PC0, ch16): V_pv / 4 (30k / 10k divider)
 * - ADC1 (PC1, ch17): I_pv at 1.0 V/A (5x amp across 0.2 ohm shunt)
 * - Boost into 24V bus: V_pv ~ (1 - D) * V_bus, so:
 *     dI*V + I*dV > 0 (left of MPP)  -> increase V_pv -> decrease duty
 *     dI*V + I*dV < 0 (right of MPP) -> decrease V_pv -> increase duty
 */

#define PWM_TOP     399U     /* 16 MHz / (399 + 1) = 40.0 kHz */
#define DUTY_MIN    80       /* 20% min duty */
#define DUTY_MAX    320      /* 80% max duty */
#define DUTY_INIT   180      /* 45% initial duty (starts right of MPP, sweeps in) */
#define DUTY_STEP   2        /* ticks per MPPT update */
#define AVG_SAMPLES 4U       /* boxcar averaging to reject switching ripple */
#define DEADBAND    200L     /* deadband on (dI*V + I*dV) cross-product */

static void pwm_init(void) {
    DDRB |= (1 << PB1);
    ICR1  = PWM_TOP;
    OCR1A = DUTY_INIT;
    /* Non-inverting Fast PWM on OC1A (PB1), Mode 14 */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13)  | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    /* AVcc reference (5.0V), prescaler 32 -> 500 kHz ADC clock */
    ADMUX  = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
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
    pwm_init();
    adc_init();

    int16_t duty = DUTY_INIT;
    int32_t v_prev = 0;
    int32_t i_prev = 0;
    uint8_t first = 1;

    while (1) {
        uint32_t v_acc = 0;
        uint32_t i_acc = 0;
        for (uint8_t k = 0; k < AVG_SAMPLES; k++) {
            v_acc += adc_read_ch(0);
            i_acc += adc_read_ch(1);
        }

        int32_t v_now = (int32_t)(v_acc / AVG_SAMPLES);
        int32_t i_now = (int32_t)(i_acc / AVG_SAMPLES);

        if (first) {
            v_prev = v_now;
            i_prev = i_now;
            first  = 0;
            duty  += DUTY_STEP;
            OCR1A  = (uint16_t)duty;
            continue;
        }

        int32_t dv = v_now - v_prev;
        int32_t di = i_now - i_prev;

        if (dv == 0) {
            if (di > 2) {
                duty -= DUTY_STEP;
            } else if (di < -2) {
                duty += DUTY_STEP;
            }
        } else {
            /* Integer cross-multiplication: sign(dI/dV + I/V) = sign(dI*V + I*dV)
               (Valid for V > 0; flip sign if dV < 0 to match division by dV) */
            int32_t inc = (di * v_now) + (i_now * dv);
            if (dv < 0) {
                inc = -inc;
            }

            if (inc > DEADBAND) {
                /* Left of MPP: increase V_pv -> decrease duty */
                duty -= DUTY_STEP;
            } else if (inc < -DEADBAND) {
                /* Right of MPP: decrease V_pv -> increase duty */
                duty += DUTY_STEP;
            }
        }

        if (duty > DUTY_MAX) {
            duty = DUTY_MAX;
        } else if (duty < DUTY_MIN) {
            duty = DUTY_MIN;
        }

        OCR1A  = (uint16_t)duty;
        v_prev = v_now;
        i_prev = i_now;
    }

    return 0;
}
