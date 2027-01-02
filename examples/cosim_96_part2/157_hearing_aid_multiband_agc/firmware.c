/*
 * Digital Hearing Aid Automatic Gain Control (AGC)
 * (Soft-Knee Audio Compressor & Output Limiter)
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * 500 Hz speech input switches from quiet whisper (0.2 Vpk, 0..10 ms)
 * to loud shout (1.8 Vpk, 10..22 ms).
 * Timer1 OC1A (PB1 / do9): 20 kHz Fast PWM -> RC filter -> V_GAIN (0..5 V),
 * controlling VCA gain from 0.2x (0 V) to 3.0x (5 V).
 * ADC0 (PC0 / channel 16): Reads rectified envelope v_env of v_ear.
 * Fast attack / slow release holds v_ear comfortably near ~0.6 Vpk.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP         799U     /* 16 MHz / (1 * 800) = 20 kHz Fast PWM */
#define DUTY_MIN        40U      /* ~0.25 V -> ~0.34x min gain */
#define DUTY_MAX        799U     /* 5.00 V  -> 3.00x max gain */

#define ENV_TARGET      200      /* Target envelope (~0.98 V -> ~0.60 Vpk v_ear) */
#define ENV_KNEE        16       /* Soft-knee deadband (+/- ~78 mV) */
#define ENV_LIMIT       280      /* Output comfort limiter threshold */

static volatile int16_t g_duty = (int16_t)DUTY_MAX;

static inline void vca_set_duty(int16_t duty)
{
    if (duty < (int16_t)DUTY_MIN) {
        duty = (int16_t)DUTY_MIN;
    } else if (duty > (int16_t)DUTY_MAX) {
        duty = (int16_t)DUTY_MAX;
    }
    g_duty = duty;
    OCR1A = (uint16_t)duty;
}

ISR(ADC_vect)
{
    int16_t env = (int16_t)ADC;
    int16_t duty = g_duty;

    if (env > ENV_LIMIT) {
        /* Hard limiter: very fast gain reduction */
        duty -= 40;
    } else if (env > (ENV_TARGET + ENV_KNEE)) {
        /* Fast attack proportional to overshoot */
        int16_t step = (int16_t)((env - ENV_TARGET) >> 2);
        if (step < 6) {
            step = 6;
        } else if (step > 30) {
            step = 30;
        }
        duty -= step;
    } else if (env < (ENV_TARGET - ENV_KNEE)) {
        /* Slow release to gently boost quiet speech */
        duty += 6;
    }

    vca_set_duty(duty);
}

static void pwm_init(void)
{
    PORTB &= (uint8_t)~(1U << PB1);
    DDRB  |= (uint8_t)(1U << PB1);

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1 = 799 (20 kHz), OC1A non-inverting */
    ICR1  = PWM_TOP;
    OCR1A = (uint16_t)DUTY_MAX;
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
        /* Soft-knee AGC compressor & limiter run in ISR(ADC_vect) */
    }
}
