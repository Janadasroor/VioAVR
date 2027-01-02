/*
 * Analog RC Servo Closed-Loop Position Controller with Potentiometer Feedback
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Inputs:
 *   ADC0 (PC0, channel 16): Position setpoint (1.5 V -> 3.5 V step at t=8 ms)
 *   ADC1 (PC1, channel 17): Servo shaft potentiometer feedback (0..5 V)
 *
 * Outputs (Timer1 Phase-Correct PWM, Mode 10, TOP=ICR1=400 -> 20 kHz):
 *   PB1 (OC1A, do9):  CW H-bridge drive
 *   PB2 (OC1B, do10): CCW H-bridge drive
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP     400U     /* 16 MHz / (2 * 1 * 400) = 20 kHz */
#define DUTY_MAX    390U     /* Slight headroom below 100% */

/* Fixed-point PD gains (Q4: divided by 16) */
#define KP_Q4       48L      /* 3.00 duty / ADC count */
#define KD_Q4       384L     /* 24.0 duty / (ADC count / sample) */
#define DEADBAND    2        /* Suppress tiny LSB chatter */

static volatile uint8_t  g_mux_ch   = 0;
static volatile int16_t  g_set_adc  = 0;
static volatile int16_t  g_prev_err = 0;

static inline void hbridge_set(int32_t cmd)
{
    if (cmd > (int32_t)DUTY_MAX) {
        cmd = (int32_t)DUTY_MAX;
    } else if (cmd < -(int32_t)DUTY_MAX) {
        cmd = -(int32_t)DUTY_MAX;
    }

    if (cmd > 0) {
        OCR1B = 0;
        OCR1A = (uint16_t)cmd;
    } else if (cmd < 0) {
        OCR1A = 0;
        OCR1B = (uint16_t)(-cmd);
    } else {
        OCR1A = 0;
        OCR1B = 0;
    }
}

ISR(ADC_vect)
{
    int16_t val = (int16_t)ADC;

    if (g_mux_ch == 0) {
        g_set_adc = val;
        g_mux_ch = 1;
        /* Switch mux to ADC1 (PC1) and start next conversion */
        ADMUX = (uint8_t)((1U << REFS0) | 1U);
    } else {
        int16_t err = g_set_adc - val;
        int16_t deriv = err - g_prev_err;
        g_prev_err = err;

        if (err > -DEADBAND && err < DEADBAND) {
            hbridge_set(0);
        } else {
            int32_t cmd = (KP_Q4 * (int32_t)err + KD_Q4 * (int32_t)deriv) >> 4;
            hbridge_set(cmd);
        }

        g_mux_ch = 0;
        /* Switch mux back to ADC0 (PC0) and start next conversion */
        ADMUX = (uint8_t)(1U << REFS0);
    }

    ADCSRA |= (uint8_t)(1U << ADSC);
}

static void pwm_init(void)
{
    PORTB &= (uint8_t)~((1U << PB1) | (1U << PB2));
    DDRB  |= (uint8_t)((1U << PB1) | (1U << PB2));

    ICR1  = PWM_TOP;
    OCR1A = 0;
    OCR1B = 0;

    /* Timer1 Mode 10: Phase Correct PWM, TOP = ICR1, both non-inverting */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));
}

static void adc_init(void)
{
    /* AVCC reference (5 V), start on ADC0 */
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRB = 0;

    /* Prescaler = 32 (500 kHz -> 26 us per conversion), interrupt enabled */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADSC) | (1U << ADIE) |
                       (1U << ADPS2) | (1U << ADPS0));
}

int main(void)
{
    pwm_init();
    adc_init();
    sei();

    for (;;) {
        /* Control loop executes in ISR(ADC_vect) */
    }
}
