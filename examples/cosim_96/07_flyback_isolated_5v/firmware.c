#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * 24V -> 5.0V Isolated Flyback Converter Controller (ATmega328P @ 16 MHz)
 *
 * - Timer1 Fast PWM (Mode 14, ICR1 TOP) on PB1 (OC1A) at 50 kHz
 * - ADC0 (PC0) reads opto-isolated Vout/2 feedback (5.0V -> 2.5V -> ADC 512)
 * - Soft-start target ramp + fixed-point PI regulation
 * - Maximum duty cycle clamped to 45% (144/320) to prevent core saturation
 */

#define PWM_TOP         319U    /* 16 MHz / (1 * (319 + 1)) = 50.0 kHz */
#define MAX_DUTY        144U    /* 45% of 320 ticks */
#define MIN_DUTY        0U

#define TARGET_ADC      512     /* 2.5V @ 5.0V AVcc => Vout = 5.0V */
#define SOFT_START_STEP 16      /* Ramps 0 -> 512 in 32 ADC samples (~1.7 ms) */

#define PI_SCALE        64L
#define INT_MAX_SUM     ((int32_t)MAX_DUTY * PI_SCALE)
#define INT_MIN_SUM     0L

static void pwm_init(void) {
    /* Configure PB1 (OC1A) as output */
    DDRB |= (1 << PB1);

    /* Fast PWM Mode 14: WGM13=1, WGM12=1, WGM11=1, WGM10=0 (ICR1 TOP) */
    /* Non-inverting output on OC1A: COM1A1=1, COM1A0=0 */
    ICR1 = PWM_TOP;
    OCR1A = MIN_DUTY;
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    /* AVcc reference (5.0V), ADC0 (PC0) input */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);

    /* Disable digital input buffer on ADC0 to reduce noise */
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
    int32_t integrator = 0;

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
        int32_t next_integrator = integrator + (err * 2L);
        if (next_integrator > INT_MAX_SUM) {
            next_integrator = INT_MAX_SUM;
        } else if (next_integrator < INT_MIN_SUM) {
            next_integrator = INT_MIN_SUM;
        }
        integrator = next_integrator;

        /* Proportional term (err/8) + integral term (integrator/64) */
        int32_t duty = (err / 8L) + (integrator / PI_SCALE);
        if (duty > (int32_t)MAX_DUTY) {
            duty = (int32_t)MAX_DUTY;
        } else if (duty < (int32_t)MIN_DUTY) {
            duty = (int32_t)MIN_DUTY;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
