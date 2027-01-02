#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Spacecraft Attitude Reaction Wheel Speed Servo
 * ATmega328P @ 16 MHz
 *
 * - PB1 (OC1A, do9) : 62.5 kHz Timer1 Fast PWM torque drive (12V flywheel motor)
 * - PB0 (do8)       : DESAT_REQ momentum saturation flag (asserted when v_rpm > 3.5V)
 * - ADC0 (PC0, channel=16) : Reaction wheel tachometer v_rpm
 * - ADC1 (PC1, channel=17) : Target angular momentum command v_cmd (2.0V -> 3.8V)
 */

#define PWM_TOP         255U    /* 16 MHz / 256 = 62.5 kHz Fast PWM */
#define PWM_INIT        128L    /* ~50% initial duty => ~2.0V tachometer */
#define DESAT_ADC       717U    /* 3.50 V momentum saturation threshold @ 5.0 V AVcc */

#define PI_SCALE        32L
#define INT_MAX_SUM     (255L * PI_SCALE)
#define INT_MIN_SUM     0L

static void pwm_init(void) {
    DDRB |= (1 << PB1);
    ICR1 = PWM_TOP;
    OCR1A = (uint16_t)PWM_INIT;
    /* Fast PWM Mode 14 (ICR1 TOP), non-inverting on OC1A */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Prescaler 32 -> 500 kHz ADC clock (~26 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
    DIDR0 = (1 << ADC0D) | (1 << ADC1D);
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
    int32_t integrator = PWM_INIT * PI_SCALE;

    /* PB0 (DESAT_REQ) output, initially LOW */
    DDRB |= (1 << PB0);
    PORTB &= (uint8_t)~(1 << PB0);

    pwm_init();
    adc_init();

    while (1) {
        uint16_t rpm_adc = adc_read_ch(0U);
        uint16_t cmd_adc = adc_read_ch(1U);

        /* Momentum saturation flag (v_rpm > 3.50 V) */
        if (rpm_adc > DESAT_ADC) {
            PORTB |= (1 << PB0);
        } else {
            PORTB &= (uint8_t)~(1 << PB0);
        }

        int32_t err = (int32_t)cmd_adc - (int32_t)rpm_adc;

        /* Integral update with anti-windup clamping */
        int32_t next_integrator = integrator + (err * 2L);
        if (next_integrator > INT_MAX_SUM) {
            next_integrator = INT_MAX_SUM;
        } else if (next_integrator < INT_MIN_SUM) {
            next_integrator = INT_MIN_SUM;
        }
        integrator = next_integrator;

        /* Fixed-point PI: P = err/2, I = integrator/32 */
        int32_t duty = (err / 2L) + (integrator / PI_SCALE);
        if (duty > (int32_t)PWM_TOP) {
            duty = (int32_t)PWM_TOP;
        } else if (duty < 0L) {
            duty = 0L;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
