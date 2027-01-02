#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Precision Egg/Lab Incubator Dual-Actuator Controller (ATmega328P @ 16 MHz)
 *
 * - ADC0 (PC0 / ch16): Chamber temperature sensor (0.1 V/degC @ 5.0V AVcc)
 *     - Setpoint: 37.5 degC -> 3.75 V -> ADC 768
 *     - Fan ON:   38.2 degC -> 3.82 V -> ADC 782
 *     - Fan OFF:  37.8 degC -> 3.78 V -> ADC 774 (hysteresis)
 * - PB1 (OC1A / do9): Timer1 Fast PWM (62.5 kHz) proportional heater
 * - PB0 (do8): Active cooling exhaust fan
 */

#define T_SET_ADC       768L    /* 37.5 degC */
#define T_FAN_ON_ADC    782L    /* 38.2 degC */
#define T_FAN_OFF_ADC   774L    /* 37.8 degC */

#define MAX_DUTY        255L
#define MIN_DUTY        0L
#define PI_SCALE        64L
#define INT_MAX_SUM     (MAX_DUTY * PI_SCALE)
#define INT_MIN_SUM     0L

static void io_pwm_init(void) {
    /* PB0 = cooling fan (OFF), PB1 = heater PWM (OC1A) */
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= ~(1 << PB0);

    /* Timer1 Fast PWM 8-bit Mode 5 (62.5 kHz @ 16 MHz), non-inverting OC1A */
    OCR1A = 0U;
    TCCR1A = (1 << COM1A1) | (1 << WGM10);
    TCCR1B = (1 << WGM12) | (1 << CS10);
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
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    uint8_t fan_on = 0U;
    int32_t integrator = 0;

    io_pwm_init();
    adc_init();

    while (1) {
        int32_t t_adc = (int32_t)adc_read();

        /* Over-temperature cooling fan control with hysteresis */
        if (!fan_on && (t_adc > T_FAN_ON_ADC)) {
            fan_on = 1U;
            PORTB |= (1 << PB0);
        } else if (fan_on && (t_adc < T_FAN_OFF_ADC)) {
            fan_on = 0U;
            PORTB &= ~(1 << PB0);
        }

        if (fan_on) {
            /* Never fight the cooling fan: turn heater OFF */
            OCR1A = 0U;
            integrator = 0;
        } else {
            int32_t err = T_SET_ADC - t_adc;

            int32_t next_int = integrator + (err * 2L);
            if (next_int > INT_MAX_SUM) {
                next_int = INT_MAX_SUM;
            } else if (next_int < INT_MIN_SUM) {
                next_int = INT_MIN_SUM;
            }
            integrator = next_int;

            int32_t duty = (err * 2L) + (integrator / PI_SCALE);
            if (duty > MAX_DUTY) {
                duty = MAX_DUTY;
            } else if (duty < MIN_DUTY) {
                duty = MIN_DUTY;
            }
            OCR1A = (uint8_t)duty;
        }
    }

    return 0;
}
