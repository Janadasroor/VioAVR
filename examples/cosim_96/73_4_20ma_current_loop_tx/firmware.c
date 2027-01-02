/*
 * Industrial 4-20 mA Current-Loop Transmitter (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 73
 *
 * Outputs:
 *   - PB1 (OC1A, do9): Timer1 7.81 kHz Fast PWM DAC (RC-filtered to VCCS gate)
 *   - PB3 (do11):      Control-loop heartbeat
 * Inputs:
 *   - ADC0 (PC0):      100 ohm sense shunt (0.40 V @ 4 mA, 1.20 V @ 12 mA, 2.00 V @ 20 mA)
 *   - ADC1 (PC1):      Process variable command (0% = 0 V -> 4 mA, 50% = 2.5 V -> 12 mA,
 *                      100% = 4.95 V -> 20 mA)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP     255U    /* 16 MHz / (8 * 256) = 7.81 kHz Fast PWM */
#define MIN_DUTY    0U
#define MAX_DUTY    255U
#define INIT_DUTY   34L     /* ~0.67 V feedforward for 4 mA loop zero */

#define I_4MA_CNT   82L     /* 0.40 V @ AVcc = 5.0 V */
#define I_SPAN_CNT  328L    /* 1.60 V span (2.00 V = 410 counts @ 20 mA) */
#define I_20MA_CNT  410L

/* Q8 fixed-point PI gains */
#define PI_SCALE    256L
#define PI_SHIFT    8
#define KP_GAIN     64L     /* 0.25 duty/count */
#define KI_GAIN     16L     /* 1/16 duty/count per sample */
#define INTEG_MIN   ((int32_t)MIN_DUTY * PI_SCALE)
#define INTEG_MAX   ((int32_t)MAX_DUTY * PI_SCALE)

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB1 (OC1A PWM DAC), PB3 (heartbeat) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB3));
    PORTB = 0U;

    /* Timer1: Mode 14 (Fast PWM, TOP = ICR1 = 255), prescaler = 8 -> 7.81 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = (uint16_t)INIT_DUTY;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS11));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    int32_t pi_integ = INIT_DUTY * PI_SCALE;
    hw_init();

    for (;;) {
        uint16_t i_adc  = adc_read(0U);
        uint16_t pv_adc = adc_read(1U);

        int32_t i_ref = I_4MA_CNT + (((int32_t)pv_adc * I_SPAN_CNT) / 1014L);
        if (i_ref > I_20MA_CNT) {
            i_ref = I_20MA_CNT;
        }
        int32_t err = i_ref - (int32_t)i_adc;

        int32_t new_integ = pi_integ + (err * KI_GAIN);
        if (new_integ < INTEG_MIN) {
            new_integ = INTEG_MIN;
        } else if (new_integ > INTEG_MAX) {
            new_integ = INTEG_MAX;
        }

        int32_t duty = ((err * KP_GAIN) + new_integ) >> PI_SHIFT;

        /* Conditional anti-windup */
        uint8_t sat_high = (duty > (int32_t)MAX_DUTY) && (err > 0);
        uint8_t sat_low  = (duty < (int32_t)MIN_DUTY) && (err < 0);
        if (!sat_high && !sat_low) {
            pi_integ = new_integ;
        }

        if (duty < (int32_t)MIN_DUTY) {
            duty = (int32_t)MIN_DUTY;
        } else if (duty > (int32_t)MAX_DUTY) {
            duty = (int32_t)MAX_DUTY;
        }

        OCR1A = (uint16_t)duty;
        PINB  = (uint8_t)(1U << PB3); /* Heartbeat */
    }
}
