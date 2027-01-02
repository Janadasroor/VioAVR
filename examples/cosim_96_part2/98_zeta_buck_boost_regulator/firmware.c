#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * ZETA Non-Inverting Buck-Boost Converter (9V / 18V Input -> Regulated 12.0V Output)
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 255) on PB1 (OC1A / do9): 62.5 kHz
 * - ADC0 (PC0, channel=16 via avr_adc_bridge) samples Vout / 4 (30k / 10k divider):
 *     12.0 V -> 3.00 V -> ~614 ADC counts (AVcc = 5.0 V)
 * - Fixed-point PI controller (Q8 integrator) with conditional-integration anti-windup
 *   holds Vout at +12.0 V across both boost (Vin = 9 V, D ~ 0.58) and
 *   buck (Vin = 18 V, D ~ 0.41) operating regimes.
 */

#define PWM_TOP     255      /* 16 MHz / (1 * (255 + 1)) = 62.5 kHz */
#define DUTY_MIN    26       /* ~10% minimum duty */
#define DUTY_MAX    192      /* 75% maximum duty */
#define DUTY_INIT   32       /* soft-start initial duty (~12.5%) */

#define TARGET_ADC  614      /* (12.0 V / 4) / 5.0 V * 1024 = 614.4 */

/* Fixed-point PI gains (Q8 scaling) */
#define KP_Q8       32       /* 0.125 counts / LSB */
#define KI_Q8       6        /* ~0.023 counts / (LSB * sample) */
#define I_MIN       ((int32_t)DUTY_MIN << 8)
#define I_MAX       ((int32_t)DUTY_MAX << 8)

static void pwm_init(void) {
    DDRB |= (1 << PB1);
    ICR1 = PWM_TOP;
    OCR1A = DUTY_INIT;
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    /* AVcc reference (5.0 V), ADC0 (PC0) */
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/sample) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    pwm_init();
    adc_init();

    int32_t integ = (int32_t)DUTY_INIT << 8;

    while (1) {
        int32_t sample = (int32_t)adc_read();
        int32_t error = (int32_t)TARGET_ADC - sample;

        int32_t p_term = KP_Q8 * error;
        int32_t next_integ = integ + (KI_Q8 * error);

        if (next_integ > I_MAX) {
            next_integ = I_MAX;
        } else if (next_integ < I_MIN) {
            next_integ = I_MIN;
        }

        int32_t duty = (p_term + next_integ) >> 8;

        /* Conditional-integration anti-windup */
        if (duty > DUTY_MAX) {
            duty = DUTY_MAX;
            if (error < 0) {
                integ = next_integ;
            }
        } else if (duty < DUTY_MIN) {
            duty = DUTY_MIN;
            if (error > 0) {
                integ = next_integ;
            }
        } else {
            integ = next_integ;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
