#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * BiPAP / CPAP Respiratory Blower Pressure PI Controller
 * ATmega328P @ 16 MHz
 *
 * - PB1 (OC1A, do9) : Timer1 Fast PWM @ 62.5 kHz driving 12V blower stage
 * - ADC0 (PC0, channel=16) : Mask airway pressure sensor v_cmh2o (2.5V = 10 cmH2O)
 * - Control loop : High-bandwidth fixed-point PI regulator rejecting 50 Hz
 *                  patient breathing flow disturbance (i_breath)
 */

#define PWM_TOP         255U    /* 16 MHz / 256 = 62.5 kHz Fast PWM */
#define PWM_INIT        107L    /* ~42% duty => ~5.0V avg => 2.5V mask pressure */
#define TARGET_ADC      512L    /* 2.50 V = 10 cmH2O @ 5.0 V AVcc */

#define PI_SCALE        16L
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
    int32_t integrator = PWM_INIT * PI_SCALE;

    pwm_init();
    adc_init();

    while (1) {
        int32_t fb = (int32_t)adc_read();
        int32_t err = TARGET_ADC - fb;

        /* Integral update with anti-windup clamping */
        int32_t next_integrator = integrator + err;
        if (next_integrator > INT_MAX_SUM) {
            next_integrator = INT_MAX_SUM;
        } else if (next_integrator < INT_MIN_SUM) {
            next_integrator = INT_MIN_SUM;
        }
        integrator = next_integrator;

        /* Fixed-point PI: P = err/2, I = integrator/16 */
        int32_t cmd = (err / 2L) + (integrator / PI_SCALE);
        if (cmd > (int32_t)PWM_TOP) {
            cmd = (int32_t)PWM_TOP;
        } else if (cmd < 0L) {
            cmd = 0L;
        }

        OCR1A = (uint16_t)cmd;
    }

    return 0;
}
