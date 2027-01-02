/*
 * Laser Diode Automatic Power Control (APC) Closed-Loop Driver
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Timer1 OC1A (PB1 / do9): 62.5 kHz Fast PWM -> 2nd-order RC filter -> v_ctl
 *   Voltage-controlled laser current source: I_ld = 20 mA/V * v_ctl (0..100 mA).
 *
 * Thermal drift at t = 10 ms reduces laser slope efficiency by 30%.
 * Monitor photodiode + TIA feeds v_opt (2.5 V = 5.0 mW) to ADC0 (channel 16).
 * Fixed-point PI loop increases I_ld automatically to hold v_opt = 2.50 V.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP         255U     /* 16 MHz / (1 * 256) = 62.5 kHz Fast PWM */
#define DUTY_MIN        0
#define DUTY_MAX        255

#define VOPT_TARGET     512      /* 2.50 V / 5.0 V * 1024 = 512 (5.0 mW) */

/* Fixed-point PI gains (Q8: scaled by 256) */
#define KP_Q8           16L
#define KI_Q8           4L
#define INT_MAX_Q8      ((int32_t)DUTY_MAX * 256L)

static volatile int32_t g_integ_q8 = 0L;

ISR(ADC_vect)
{
    int16_t adc = (int16_t)ADC;
    int32_t err = (int32_t)(VOPT_TARGET - adc);

    int32_t p_term = KP_Q8 * err;
    int32_t integ = g_integ_q8 + KI_Q8 * err;

    if (integ > INT_MAX_Q8) {
        integ = INT_MAX_Q8;
    } else if (integ < 0L) {
        integ = 0L;
    }

    int32_t duty = (p_term + integ) >> 8;

    if (duty < DUTY_MIN) {
        duty = DUTY_MIN;
    } else if (duty > DUTY_MAX) {
        duty = DUTY_MAX;
    } else {
        g_integ_q8 = integ;
    }

    OCR1A = (uint16_t)duty;
}

static void pwm_init(void)
{
    PORTB &= (uint8_t)~(1U << PB1);
    DDRB  |= (uint8_t)(1U << PB1);

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1 = 255 (62.5 kHz), OC1A non-inverting */
    ICR1  = PWM_TOP;
    OCR1A = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void adc_init(void)
{
    /* AVCC (5.0 V) reference, ADC0 (PC0), right-adjusted */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Free-running auto-trigger (ADTS2:0 = 000) */
    ADCSRB = 0;
    /* Prescaler = 32 (500 kHz ADC clock -> 26 us per conversion) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADSC) | (1U << ADATE) |
                       (1U << ADIE) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void)
{
    pwm_init();
    adc_init();
    sei();

    for (;;) {
        /* Closed-loop PI APC regulation runs in ISR(ADC_vect) */
    }
}
