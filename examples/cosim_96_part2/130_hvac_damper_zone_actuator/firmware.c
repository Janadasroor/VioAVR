#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * HVAC Multi-Zone Motorized Air Damper Servo & Room Temperature Regulator
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 255) on PB1 (OC1A / do9): 62.5 kHz
 *     Drives motorized damper actuator RC dynamics (0..5 V = 0..100% open).
 * - ADC0 (PC0, channel=16 via avr_adc_bridge) reads room thermistor v_temp:
 *     2.50 V = 22 C setpoint (512 ADC counts @ AVcc = 5.0 V).
 * - Fixed-point PI controller (Q8 integrator) with conditional anti-windup
 *   opens the cooling damper proportionally to reject the solar heat load step.
 */

#define PWM_TOP         255U
#define SETPOINT_ADC    512      /* 2.50 V / 5.00 V * 1024 */

/* Fixed-point PI gains (Q8 scaling) */
#define KP_Q8           256      /* 1.00 PWM counts / ADC LSB */
#define KI_Q8           16       /* 0.0625 PWM counts / (ADC LSB * sample) */
#define I_MIN           0L
#define I_MAX           ((int32_t)PWM_TOP << 8)

static void pwm_init(void) {
    DDRB |= (1 << PB1);
    ICR1 = PWM_TOP;
    OCR1A = 0;
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/sample) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

int main(void) {
    pwm_init();
    adc_init();

    int32_t integ = 0;

    while (1) {
        int32_t sample = (int32_t)adc_read();
        /* Positive error when room is hotter than 22 C setpoint (2.5 V) */
        int32_t error = sample - SETPOINT_ADC;

        int32_t p_term = KP_Q8 * error;
        int32_t next_integ = integ + (KI_Q8 * error);

        if (next_integ > I_MAX) {
            next_integ = I_MAX;
        } else if (next_integ < I_MIN) {
            next_integ = I_MIN;
        }

        int32_t duty = (p_term + next_integ) >> 8;

        /* Conditional-integration anti-windup */
        if (duty > (int32_t)PWM_TOP) {
            duty = (int32_t)PWM_TOP;
            if (error < 0) {
                integ = next_integ;
            }
        } else if (duty < 0) {
            duty = 0;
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
