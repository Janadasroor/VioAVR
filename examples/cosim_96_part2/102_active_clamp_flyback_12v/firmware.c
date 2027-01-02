#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Active-Clamp Flyback Converter (24V -> 12.0V) Controller
 * ATmega328P @ 16 MHz
 *
 * - Timer1 Phase-Correct PWM (Mode 10, ICR1 TOP) at 50 kHz:
 *     PB1 (OC1A, do9)  : SW_MAIN  (non-inverting, active around TCNT1 = 0)
 *     PB2 (OC1B, do10) : SW_CLAMP (inverting, active around TCNT1 = ICR1)
 *     Hardware dead-time enforced by OCR1B = OCR1A + DEAD_TIME
 * - ADC0 (PC0, channel=16) reads Vout / 4 divider (12.0V -> 3.0V -> ADC 614)
 * - Soft-start target ramp + fixed-point PI regulation with anti-windup
 */

#define PWM_TOP         160U    /* 16 MHz / (2 * 1 * 160) = 50.0 kHz */
#define DEAD_TIME       8U      /* 8 * 62.5 ns = 500 ns dead-time per edge */
#define MAX_DUTY        80U     /* 50% max duty cycle */
#define MIN_DUTY        4U      /* Minimum main pulse width */

#define TARGET_ADC      614     /* 3.0V @ 5.0V AVcc => Vout = 12.0V */
#define SOFT_START_STEP 16      /* Ramps 0 -> 614 in ~39 ADC samples (~2.0 ms) */

#define PI_SCALE        256L
#define INT_MAX_SUM     ((int32_t)MAX_DUTY * PI_SCALE)
#define INT_MIN_SUM     ((int32_t)MIN_DUTY * PI_SCALE)

static void pwm_init(void) {
    /* Configure PB1 (OC1A) and PB2 (OC1B) as outputs */
    DDRB |= (1 << PB1) | (1 << PB2);

    /* Phase-Correct PWM Mode 10: WGM13=1, WGM12=0, WGM11=1, WGM10=0 (ICR1 TOP) */
    /* OC1A non-inverting: COM1A1=1, COM1A0=0 (HIGH when TCNT1 < OCR1A) */
    /* OC1B inverting:     COM1B1=1, COM1B0=1 (HIGH when TCNT1 > OCR1B) */
    ICR1 = PWM_TOP;
    OCR1A = MIN_DUTY;
    OCR1B = MIN_DUTY + DEAD_TIME;
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << COM1B0) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << CS10);
}

static void adc_init(void) {
    /* AVcc reference (5.0V), ADC0 (PC0) input */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);

    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    int32_t target = 0;
    int32_t integrator = 48L * PI_SCALE; /* Seed near ~30% for smooth startup */

    pwm_init();
    adc_init();

    while (1) {
        int32_t fb = (int32_t)adc_read();

        /* Soft-start ramp on reference */
        if (target < TARGET_ADC) {
            target += SOFT_START_STEP;
            if (target > TARGET_ADC) {
                target = TARGET_ADC;
            }
        }

        int32_t err = target - fb;

        /* Fixed-point PI update with anti-windup clamping */
        int32_t next_integrator = integrator + err;
        if (next_integrator > INT_MAX_SUM) {
            next_integrator = INT_MAX_SUM;
        } else if (next_integrator < INT_MIN_SUM) {
            next_integrator = INT_MIN_SUM;
        }
        integrator = next_integrator;

        /* Proportional (err/64) + Integral (integrator/256) */
        int32_t duty = (err / 64L) + (integrator / PI_SCALE);
        if (duty > (int32_t)MAX_DUTY) {
            duty = (int32_t)MAX_DUTY;
        } else if (duty < (int32_t)MIN_DUTY) {
            duty = (int32_t)MIN_DUTY;
        }

        uint16_t d = (uint16_t)duty;
        OCR1A = d;
        uint16_t cmp_b = (uint16_t)(d + DEAD_TIME);
        if (cmp_b >= PWM_TOP) {
            cmp_b = PWM_TOP;
        }
        OCR1B = cmp_b;
    }

    return 0;
}
