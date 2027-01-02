#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * DC Motor Current / Torque Control Loop (ATmega328P @ 16 MHz)
 *
 * - Timer1 Fast PWM (Mode 14, ICR1 TOP) on PB1 (OC1A) at 40 kHz
 * - ADC0 (PC0): Low-side shunt current sense (0.2 ohm x 5 = 1.0 V/A)
 * - ADC1 (PC1): Torque/current reference input (1.0 V/A: 1.5V -> 1.5A, 3.0V -> 3.0A)
 * - Fixed-point PI current controller with anti-windup clamping
 */

#define PWM_TOP     399U    /* 16 MHz / (1 * (399 + 1)) = 40.0 kHz */
#define MAX_DUTY    360U    /* 90% max duty cycle */
#define MIN_DUTY    0U

#define PI_SCALE    64L
#define INT_MAX_SUM ((int32_t)MAX_DUTY * PI_SCALE)
#define INT_MIN_SUM 0L

static void pwm_init(void) {
    /* PB1 (OC1A) as output */
    DDRB |= (1 << PB1);

    /* Fast PWM Mode 14: ICR1 TOP, non-inverting OC1A */
    ICR1 = PWM_TOP;
    OCR1A = MIN_DUTY;
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    /* AVcc reference (5.0V) */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);

    /* Disable digital input buffers on ADC0 and ADC1 */
    DIDR0 = (1 << ADC0D) | (1 << ADC1D);
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1 << REFS0) | (ch & 0x07U));
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    int32_t integrator = 0;

    pwm_init();
    adc_init();

    while (1) {
        int32_t i_meas = (int32_t)adc_read(0U);
        int32_t i_ref  = (int32_t)adc_read(1U);

        int32_t err = i_ref - i_meas;

        /* Fixed-point integral accumulation with anti-windup */
        int32_t next_int = integrator + (err * 4L);
        if (next_int > INT_MAX_SUM) {
            next_int = INT_MAX_SUM;
        } else if (next_int < INT_MIN_SUM) {
            next_int = INT_MIN_SUM;
        }
        integrator = next_int;

        /* PI output: Kp = 1/8, Ki = 4/64 (1/16) per control cycle (~104 us) */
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
