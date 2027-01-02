/*
 * Two-Phase 180-degree Interleaved Boost Converter (12V -> 24V @ 2A)
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Timer1 Phase-Correct PWM (Mode 10, TOP = ICR1 = 200, prescaler = 1 -> 40 kHz):
 *   OC1A (PB1 / do9):  Non-inverting (COM1A = 10) -> pulse centered at BOTTOM (0 deg)
 *   OC1B (PB2 / do10): Inverting     (COM1B = 11) -> pulse centered at TOP   (180 deg)
 *                      OCR1B = ICR1 - duty gives identical duty cycle, shifted 180 deg.
 *
 * ADC0 (PC0 / channel 16): Samples Vout / 8 (AVCC = 5.0 V -> 24.0 V => 3.0 V => 614 counts).
 * Control: Fixed-point PI voltage regulation with soft-start ramp and matched
 *          phase duty cycles for balanced current sharing (I(L1) ≈ I(L2)).
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP       200U     /* 16 MHz / (2 * 1 * 200) = 40 kHz per phase */
#define DUTY_MIN      0U
#define DUTY_MAX      140U     /* 70% max duty cycle clamp */

#define VOUT_TARGET   614      /* (24.0 V / 8) / 5.0 V * 1024 = 614.4 */
#define SS_START      307      /* Start ramp near Vin (~12 V) */
#define SS_STEP       8        /* Soft-start ramp step per ADC sample (~1.0 ms) */

/* Fixed-point PI gains (Q8: scaled by 256) */
#define KP_Q8         8L       /* 0.03125 duty / count */
#define KI_Q8         1L       /* 0.0039 duty / (count * sample) */
#define DUTY_SLEW_MAX 1        /* Max duty change per ADC update */
#define DUTY_FF       104L     /* Nominal boost feedforward ~52% (incl. diode/DCR drop) */
#define INT_MAX_Q8    ((int32_t)DUTY_MAX * 256L)

static volatile int16_t  g_ref = SS_START;
static volatile int32_t  g_integ_q8 = DUTY_FF * 256L;
static volatile uint16_t g_duty = (uint16_t)DUTY_FF;

static inline void pwm_set_duty(uint16_t duty)
{
    if (duty > DUTY_MAX) {
        duty = DUTY_MAX;
    }
    OCR1A = duty;              /* Phase 1: centered at TCNT1 = 0   (0 deg)   */
    OCR1B = PWM_TOP - duty;    /* Phase 2: centered at TCNT1 = TOP (180 deg) */
    g_duty = duty;
}

ISR(ADC_vect)
{
    int16_t adc = (int16_t)ADC;

    /* Soft-start reference ramp */
    int16_t ref = g_ref;
    if (ref < VOUT_TARGET) {
        ref += SS_STEP;
        if (ref > VOUT_TARGET) {
            ref = VOUT_TARGET;
        }
        g_ref = ref;
    }

    int32_t err = (int32_t)(ref - adc);

    /* PI calculation with conditional anti-windup */
    int32_t p_term = KP_Q8 * err;
    int32_t integ = g_integ_q8 + KI_Q8 * err;

    if (integ > INT_MAX_Q8) {
        integ = INT_MAX_Q8;
    } else if (integ < 0) {
        integ = 0;
    }

    int32_t target_duty = (p_term + integ) >> 8;

    if (target_duty < (int32_t)DUTY_MIN) {
        target_duty = (int32_t)DUTY_MIN;
    } else if (target_duty > (int32_t)DUTY_MAX) {
        target_duty = (int32_t)DUTY_MAX;
    } else {
        g_integ_q8 = integ;
    }

    /* Slew-rate limit duty transitions to suppress LC ringing */
    int32_t cur_duty = (int32_t)g_duty;
    int32_t diff = target_duty - cur_duty;
    if (diff > DUTY_SLEW_MAX) {
        target_duty = cur_duty + DUTY_SLEW_MAX;
    } else if (diff < -DUTY_SLEW_MAX) {
        target_duty = cur_duty - DUTY_SLEW_MAX;
    }

    pwm_set_duty((uint16_t)target_duty);
}

static void pwm_init(void)
{
    /* PB1 (OC1A) and PB2 (OC1B) as outputs, initially low */
    PORTB &= (uint8_t)~((1U << PB1) | (1U << PB2));
    DDRB  |= (uint8_t)((1U << PB1) | (1U << PB2));

    /*
     * Timer1 Mode 10: Phase Correct PWM, TOP = ICR1 (WGM13=1, WGM11=1)
     * OC1A non-inverting: COM1A1=1, COM1A0=0 (pulse centered at BOTTOM, 0 deg)
     * OC1B inverting:     COM1B1=1, COM1B0=1 (pulse centered at TOP, 180 deg)
     */
    ICR1  = PWM_TOP;
    OCR1A = 0;
    OCR1B = PWM_TOP;

    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10)); /* Prescaler = 1 (16 MHz) */
}

static void adc_init(void)
{
    /* AVCC reference (5.0 V), channel ADC0 (PC0), right-adjusted */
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
        /* Closed-loop PI regulation runs in ISR(ADC_vect) */
    }
}
