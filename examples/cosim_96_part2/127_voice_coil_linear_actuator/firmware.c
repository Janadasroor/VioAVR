/*
 * Precision Voice-Coil Linear Actuator Position Servo (HDD / Autofocus Lens)
 * VioAVR + VioMATRIXC Co-Simulation Example 127 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 Mode 14 Fast PWM (ICR1 = 399, prescaler = 8 -> 5 kHz bidirectional drive)
 *       PB1 (OC1A / do9) -> FWD H-bridge leg (+motion, toward 5.0V)
 *       PB2 (OC1B / do10) -> REV H-bridge leg (-motion, toward 0.0V)
 *   - ADC0 (PC0, channel=16): optical position feedback v_pos (0..5V, centered @ 2.5V)
 *   - ADC1 (PC1, channel=17): target position command v_cmd (1.5V -> 3.5V step)
 *   - Fixed-point Q8 PID position servo with derivative-on-measurement (no kick)
 *     and conditional-integration anti-windup
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         399U    /* 16 MHz / (8 * 400) = 5 kHz Fast PWM */

/* Q8 fixed-point PID gains (scaled by 256) */
#define KP_Q8           1024L   /* 4.0 PWM counts / ADC LSB */
#define KI_Q8           24L     /* ~0.094 PWM counts / (ADC LSB * sample) */
#define KD_Q8           6400L   /* 25.0 PWM counts / (ADC LSB / sample) */
#define INTEG_MAX_Q8    ((int32_t)PWM_TOP * 256L)
#define INTEG_MIN_Q8    (-(int32_t)PWM_TOP * 256L)

static void hw_init(void) {
    /* PB1 (OC1A, FWD) and PB2 (OC1B, REV) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB2));
    PORTB = 0U;

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1, non-inverting OC1A & OC1B, prescaler = 8 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    OCR1B  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS11));

    /* ADC: AVcc ref (5.0V), prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    int32_t integ_q8 = 0L;
    int32_t prev_pos = 512L; /* Starts centered at 2.50 V */

    hw_init();

    for (;;) {
        int32_t pos = (int32_t)adc_read(0U);
        int32_t cmd = (int32_t)adc_read(1U);
        int32_t err = cmd - pos;

        /* Derivative on measurement prevents step kick at t=10 ms */
        int32_t d_pos = pos - prev_pos;
        prev_pos = pos;

        int32_t p_term_q8 = err * KP_Q8;
        int32_t d_term_q8 = -d_pos * KD_Q8;
        int32_t new_integ_q8 = integ_q8 + (err * KI_Q8);
        if (new_integ_q8 > INTEG_MAX_Q8) {
            new_integ_q8 = INTEG_MAX_Q8;
        } else if (new_integ_q8 < INTEG_MIN_Q8) {
            new_integ_q8 = INTEG_MIN_Q8;
        }

        int32_t u = (p_term_q8 + new_integ_q8 + d_term_q8) >> 8;

        /* Conditional-integration anti-windup */
        uint8_t sat_hi = (u > (int32_t)PWM_TOP) && (err > 0);
        uint8_t sat_lo = (u < -(int32_t)PWM_TOP) && (err < 0);
        if (!sat_hi && !sat_lo) {
            integ_q8 = new_integ_q8;
        }

        /* Sign-magnitude H-bridge PWM drive */
        if (u >= 0L) {
            uint16_t duty = (u > (int32_t)PWM_TOP) ? PWM_TOP : (uint16_t)u;
            OCR1B = 0U;
            OCR1A = duty;
        } else {
            int32_t mag = -u;
            uint16_t duty = (mag > (int32_t)PWM_TOP) ? PWM_TOP : (uint16_t)mag;
            OCR1A = 0U;
            OCR1B = duty;
        }
    }

    return 0;
}
