/*
 * 12V -> 3.3V Two-Phase 180-degree Interleaved Buck Converter
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Timer1 Phase-Correct PWM (Mode 10, TOP = ICR1 = 200, prescaler = 1 -> 40 kHz):
 *   OC1A (PB1): Non-inverting (COM1A = 10) -> pulse centered at BOTTOM (0 deg)
 *   OC1B (PB2): Inverting     (COM1B = 11) -> pulse centered at TOP   (180 deg)
 *               OCR1B = ICR1 - duty gives identical duty cycle, shifted 180 deg.
 *
 * ADC0 (PC0): Samples Vout directly (AVCC = 5.0 V reference -> 3.3 V = 676 counts).
 * Control: Fixed-point PI regulator with soft-start ramp.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP       200U     /* 16 MHz / (2 * 1 * 200) = 40 kHz */
#define DUTY_MIN      0U
#define DUTY_MAX      140U     /* 70% max duty clamp */

#define VOUT_TARGET   676      /* 3.3 V / 5.0 V * 1024 */
#define SS_STEP       12       /* Soft-start ramp step per ADC sample (~1.5 ms) */

/* Fixed-point PI gains (Q8: divided by 256) */
#define KP_Q8         28L      /* ~0.109 duty / count */
#define KI_Q8         6L       /* ~0.023 duty / (count * sample) */
#define INT_MAX_Q8    ((int32_t)DUTY_MAX * 256L)

static volatile int16_t  g_ref = 0;
static volatile int32_t  g_integ_q8 = 0;
static volatile uint16_t g_duty = 0;

static inline void pwm_set_duty(uint16_t duty)
{
    if (duty > DUTY_MAX) {
        duty = DUTY_MAX;
    }
    OCR1A = duty;              /* Phase A: centered at TCNT1 = 0   (0 deg)   */
    OCR1B = PWM_TOP - duty;    /* Phase B: centered at TCNT1 = TOP (180 deg) */
    g_duty = duty;
}

ISR(ADC_vect)
{
    int16_t adc = (int16_t)ADC;

    /* Linear soft-start ramp to prevent inrush current and overshoot */
    int16_t ref = g_ref;
    if (ref < VOUT_TARGET) {
        ref += SS_STEP;
        if (ref > VOUT_TARGET) {
            ref = VOUT_TARGET;
        }
        g_ref = ref;
    }

    int32_t err = (int32_t)(ref - adc);

    /* PI calculation with anti-windup clamping */
    int32_t p_term = KP_Q8 * err;
    int32_t integ = g_integ_q8 + KI_Q8 * err;

    if (integ > INT_MAX_Q8) {
        integ = INT_MAX_Q8;
    } else if (integ < 0) {
        integ = 0;
    }

    int32_t out_q8 = p_term + integ;
    int32_t duty = out_q8 >> 8;

    if (duty < (int32_t)DUTY_MIN) {
        duty = (int32_t)DUTY_MIN;
    } else if (duty > (int32_t)DUTY_MAX) {
        duty = (int32_t)DUTY_MAX;
    } else {
        g_integ_q8 = integ;
    }

    pwm_set_duty((uint16_t)duty);
}

static void pwm_init(void)
{
    /* PB1 (OC1A) and PB2 (OC1B) as outputs, initially low */
    PORTB &= (uint8_t)~((1U << PB1) | (1U << PB2));
    DDRB  |= (uint8_t)((1U << PB1) | (1U << PB2));

    /*
     * Timer1 Mode 10: Phase Correct PWM, TOP = ICR1 (WGM13=1, WGM11=1)
     * OC1A non-inverting: COM1A1=1, COM1A0=0 (pulse centered at BOTTOM)
     * OC1B inverting:     COM1B1=1, COM1B0=1 (pulse centered at TOP -> 180 deg)
     */
    ICR1  = PWM_TOP;
    OCR1A = 0;
    OCR1B = PWM_TOP;

    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10)); /* Prescaler = 1 (16 MHz) */
}

static void adc_init(void)
{
    /* AVCC reference (5 V), channel ADC0 (PC0), right-adjusted */
    ADMUX = (uint8_t)(1U << REFS0);

    /* Free-running auto-trigger (ADTS2:0 = 000) */
    ADCSRB = 0;

    /*
     * Prescaler = 32 (500 kHz ADC clock -> 26 us per conversion)
     * Enable ADC, auto-trigger, interrupt, and start first conversion
     */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADSC) | (1U << ADATE) |
                       (1U << ADIE) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void)
{
    pwm_init();
    adc_init();
    sei();

    for (;;) {
        /* Closed-loop regulation runs in ISR(ADC_vect) */
    }
}
