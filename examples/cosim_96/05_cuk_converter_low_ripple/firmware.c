#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * 12V -> -5.0V Low-Ripple Cuk Converter Digital PI Controller
 * MCU: ATmega328P @ 16 MHz
 *
 * PWM output: PB1 (OC1A), Timer1 Fast PWM mode 14 (ICR1 = 319 -> 50 kHz)
 * ADC input : PC0 (ADC0), inverted feedback Vfb = -Vout / 2.0 (-5.0V -> +2.5V)
 */

#define PWM_TOP          319U
#define DUTY_MIN         16        /* 5.0% minimum duty */
#define DUTY_MAX         180       /* 56.25% maximum duty */

#define ADC_TARGET_REF   512       /* 2.50V / 5.00V * 1024 */
#define SOFTSTART_STEP   4         /* Gentle target ramp step per sample */

/* Fixed-point PI gains (scaled by 256) */
#define KP_Q8            4         /* ~0.016 ticks / ADC count */
#define KI_Q8            1         /* ~0.0039 ticks / (ADC count * sample) */
#define INTEG_MAX        ((int32_t)DUTY_MAX * 256 / KI_Q8)

static void pwm_init(void)
{
    /* PB1 (OC1A) as output */
    DDRB |= (1U << DDB1);

    /* Fast PWM mode 14: WGM13:0 = 1110, non-inverting OC1A, prescaler = 1 */
    TCCR1A = (1U << COM1A1) | (1U << WGM11);
    TCCR1B = (1U << WGM13) | (1U << WGM12) | (1U << CS10);
    ICR1   = PWM_TOP;
    OCR1A  = DUTY_MIN;
}

static void adc_init(void)
{
    /* AVcc reference (5.0V), channel ADC0 (PC0) */
    ADMUX = (1U << REFS0);

    /* Enable ADC, prescaler = 32 -> 500 kHz ADC clock (~26 us / conversion) */
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait for conversion complete */
    }
    return ADC;
}

int main(void)
{
    int16_t target = 0;
    int32_t integ  = 0;

    pwm_init();
    adc_init();

    /* Discard first dummy conversion */
    (void)adc_read_ch0();

    for (;;) {
        uint16_t fb = adc_read_ch0();

        /* Soft-start reference ramp */
        if (target < ADC_TARGET_REF) {
            target += SOFTSTART_STEP;
            if (target > ADC_TARGET_REF) {
                target = ADC_TARGET_REF;
            }
        }

        int32_t err = (int32_t)target - (int32_t)fb;

        /* Integral update with anti-windup clamp */
        integ += err;
        if (integ > INTEG_MAX) {
            integ = INTEG_MAX;
        } else if (integ < 0) {
            integ = 0;
        }

        /* PI control law */
        int32_t duty = (err * KP_Q8 + integ * KI_Q8) >> 8;

        /* Duty cycle clamp */
        if (duty < DUTY_MIN) {
            duty = DUTY_MIN;
        } else if (duty > DUTY_MAX) {
            duty = DUTY_MAX;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
