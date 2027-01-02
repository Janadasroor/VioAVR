#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * 100 Hz half-wave pulse drive on PB1 (OC1A / do9):
 *   Timer1 Mode 14 Fast PWM, prescaler = 8 (2 MHz, 0.5 us/tick)
 *   TOP = ICR1 = 19999 (10.0 ms period = 100 Hz)
 *   Half-wave max duty = 10000 (5.0 ms = 50% duty cycle)
 */
#define PWM_TOP         19999U
#define PWM_MAX_HALF    12000U
#define PWM_MIN_DUTY    400U
#define PWM_INIT_DUTY   1500U

/*
 * Accelerometer envelope sensor on ADC0 (PC0 = channel 16), AVcc = 5.0 V:
 *   Target amplitude = 2.50 V -> 512 counts
 */
#define AMP_TARGET_ADC  512

/* Q8 fixed-point PI gains with conditional anti-windup */
#define KP_Q8           3200L   /* 12.5 counts/LSB */
#define KI_Q8           24L     /* 0.094 counts/(LSB * step) */
#define AW_BAND_ADC     180
#define INT_MAX_Q8      ((int32_t)PWM_MAX_HALF << 8)
#define INT_MIN_Q8      ((int32_t)PWM_MIN_DUTY << 8)

static void pwm_init_100hz(void) {
    DDRB |= (uint8_t)(1U << PB1);
    ICR1 = PWM_TOP;
    OCR1A = PWM_INIT_DUTY;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS11));
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    int32_t integ_q8 = ((int32_t)PWM_INIT_DUTY << 8);

    pwm_init_100hz();
    adc_init();

    while (1) {
        int16_t v_adc = (int16_t)adc_read0();
        int32_t err = (int32_t)AMP_TARGET_ADC - (int32_t)v_adc;

        /* Conditional integration prevents windup during 100 Hz startup/off-time */
        if (err > -AW_BAND_ADC && err < AW_BAND_ADC) {
            integ_q8 += err * KI_Q8;
            if (integ_q8 > INT_MAX_Q8) {
                integ_q8 = INT_MAX_Q8;
            } else if (integ_q8 < INT_MIN_Q8) {
                integ_q8 = INT_MIN_Q8;
            }
        }

        int32_t duty = ((err * KP_Q8) + integ_q8) >> 8;
        if (duty < (int32_t)PWM_MIN_DUTY) {
            duty = (int32_t)PWM_MIN_DUTY;
        } else if (duty > (int32_t)PWM_MAX_HALF) {
            duty = (int32_t)PWM_MAX_HALF;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
