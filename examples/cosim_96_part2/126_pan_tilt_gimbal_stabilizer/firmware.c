#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Camera Gimbal Active Roll Stabilizer (Disturbance-Rejecting Servo Loop)
 * ATmega328P @ 16 MHz
 *
 * - Base disturbance: 40 Hz hand-shake (v_shake = 1.0 Vpk * sin(2*pi*40*t))
 * - Horizon sensor: v_cam = 2.5V + v_shake - v_gimbal -> ADC0 (PC0, channel=16)
 * - Actuator drive: PB1 (OC1A, do9) Timer1 Fast PWM @ 62.5 kHz -> RC LPF -> v_gimbal
 * - Control loop: High-gain fixed-point PI servo regulating v_cam = 2.5V (ADC 512)
 */

#define PWM_TOP         255U    /* 16 MHz / 256 = 62.5 kHz Fast PWM */
#define PWM_MID         128L    /* 2.5 V neutral center */
#define TARGET_ADC      512L    /* 2.5 V horizon center @ 5.0 V AVcc */

#define PI_SCALE        64L
#define INT_MAX_SUM     (255L * PI_SCALE)
#define INT_MIN_SUM     0L

static void pwm_init(void) {
    DDRB |= (1 << PB1);
    ICR1 = PWM_TOP;
    OCR1A = (uint16_t)PWM_MID;
    /* Fast PWM Mode 14 (ICR1 TOP), non-inverting on OC1A */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Prescaler 16 -> 1 MHz ADC clock (~13 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2);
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
    int32_t integrator = PWM_MID * PI_SCALE;

    pwm_init();
    adc_init();

    while (1) {
        int32_t fb = (int32_t)adc_read();

        /* Positive error => camera tilted up by shake => increase gimbal drive */
        int32_t err = fb - TARGET_ADC;

        /* Integral update with anti-windup clamping */
        int32_t next_integrator = integrator + err;
        if (next_integrator > INT_MAX_SUM) {
            next_integrator = INT_MAX_SUM;
        } else if (next_integrator < INT_MIN_SUM) {
            next_integrator = INT_MIN_SUM;
        }
        integrator = next_integrator;

        /* Balanced PI output: P = err/4, I = integrator/64 (in 8-bit PWM ticks) */
        int32_t cmd = (err / 4L) + (integrator / PI_SCALE);
        if (cmd > (int32_t)PWM_TOP) {
            cmd = (int32_t)PWM_TOP;
        } else if (cmd < 0L) {
            cmd = 0L;
        }

        OCR1A = (uint16_t)cmd;
    }

    return 0;
}
