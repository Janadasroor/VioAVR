/*
 * Example 03: +12V -> -12V Inverting Buck-Boost Converter
 * MCU: ATmega328P @ 16 MHz
 *
 * PWM Output:  PB1 (OC1A), Timer1 Fast PWM mode 14 (TOP=ICR1=399 -> 40 kHz)
 * Feedback:    PC0 (ADC0), level-shifted inverted sense: Vfb = -Vout / 5.0
 *              Target -12.0V -> Vfb = +2.40V -> ADC ~= 492 (5.0V AVcc ref)
 * Control:     Soft-start ramp + PI regulator with anti-windup and duty clamp [5%, 70%]
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP          399u   /* 16 MHz / (1 * (399 + 1)) = 40 kHz */
#define DUTY_MIN         20u    /* 5% of 400 */
#define DUTY_MAX         280u   /* 70% of 400 */
#define DUTY_INIT        160u   /* 40% initial soft-start duty */

/* Target feedback: -12.0V -> +2.40V -> 2.40 / 5.00 * 1024 = 491.52 -> 492 */
#define ADC_TARGET       492

/* PI gains in fixed-point (scaled by 256) - damped for inverting buck-boost RHP zero */
#define KP_Q8            16     /* 0.0625 duty counts per ADC count */
#define KI_Q8            2      /* ~0.0078 duty counts per ADC count per 25 us cycle */

/* Anti-windup integrator bounds (Q8 units: 0 .. 280 * 256) */
#define INTEGRAL_MAX_Q8  (280L * 256L)
#define INTEGRAL_MIN_Q8  (0L)

static void timer1_pwm_init(void)
{
    /* PB1 (OC1A) as output */
    DDRB |= (1 << PB1);

    /* Fast PWM mode 14: WGM13:0 = 1110, TOP = ICR1, non-inverting OC1A */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10); /* prescaler = 1 */

    ICR1 = PWM_TOP;
    OCR1A = DUTY_INIT;
}

static void adc_init(void)
{
    /* AVcc reference (REFS0=1), right-adjusted, channel 0 (PC0/ADC0) */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 16 (1 MHz ADC clock -> ~13 us per conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2);
    ADCSRB = 0;

    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static uint16_t clamp_duty(int32_t val)
{
    if (val < (int32_t)DUTY_MIN) {
        return DUTY_MIN;
    }
    if (val > (int32_t)DUTY_MAX) {
        return DUTY_MAX;
    }
    return (uint16_t)val;
}

int main(void)
{
    int32_t integrator_q8 = (int32_t)DUTY_INIT * 256L;
    int32_t soft_target = 160;

    adc_init();
    timer1_pwm_init();

    for (;;) {
        /* Synchronize control update to Timer1 PWM cycle (40 kHz / 25 us) */
        while (!(TIFR1 & (1 << TOV1))) {
            /* wait for PWM cycle boundary */
        }
        TIFR1 = (1 << TOV1); /* clear overflow flag */

        /* Sample inverted level-shifted output voltage feedback */
        uint16_t adc_val = adc_read_ch0();

        /* Soft-start ramp: bring target from 160 up to 492 over ~1.4 ms */
        if (soft_target < ADC_TARGET) {
            soft_target += 6;
            if (soft_target > ADC_TARGET) {
                soft_target = ADC_TARGET;
            }
        }

        /* Positive error when |Vout| < 12V -> increase duty */
        int32_t err = soft_target - (int32_t)adc_val;

        /* Integrate error with anti-windup */
        int32_t next_int_q8 = integrator_q8 + (int32_t)KI_Q8 * err;
        if (next_int_q8 > INTEGRAL_MAX_Q8) {
            next_int_q8 = INTEGRAL_MAX_Q8;
        } else if (next_int_q8 < INTEGRAL_MIN_Q8) {
            next_int_q8 = INTEGRAL_MIN_Q8;
        }

        /* PI output */
        int32_t u_q8 = ((int32_t)KP_Q8 * err) + next_int_q8;
        int32_t duty_raw = u_q8 >> 8;
        uint16_t duty = clamp_duty(duty_raw);

        /* Conditional integration anti-windup */
        if (!((duty == DUTY_MAX && err > 0) || (duty == DUTY_MIN && err < 0))) {
            integrator_q8 = next_int_q8;
        }

        OCR1A = duty;
    }

    return 0;
}
