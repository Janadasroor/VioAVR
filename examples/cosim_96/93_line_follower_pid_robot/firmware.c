#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Differential-Drive Line-Follower Robot Closed-Loop Lateral PID Controller
 * MCU: ATmega328P @ 16 MHz
 *
 * Left motor PWM  : PB1 (OC1A / do9), Timer1 8-bit Fast PWM @ 62.5 kHz
 * Right motor PWM : PB2 (OC1B / do10), Timer1 8-bit Fast PWM @ 62.5 kHz
 * IR error sensor : PC0 (ADC0 / ch 16), V_err = 2.5V + y (2.5V = centered, ADC=512)
 *
 * Steering law    : PWM_L = BASE - u, PWM_R = BASE + u
 */

#define PWM_BASE        140
#define PWM_MIN         0
#define PWM_MAX         255
#define ADC_CENTER      512

/* Fixed-point PD/PID steering gains (Q8 scale) */
#define KP_Q8           64      /* 0.25 ticks / ADC count */
#define KI_Q8           1       /* gentle integral trim */
#define KD_Q8           192     /* strong derivative damping */
#define INTEG_MAX       4096

static void pwm_init(void)
{
    /* PB1 (OC1A) and PB2 (OC1B) as outputs */
    DDRB  |= (1U << DDB1) | (1U << DDB2);

    /* Timer1 Fast PWM 8-bit (Mode 5), non-inverting OC1A/OC1B, prescaler=1 -> 62.5 kHz */
    TCCR1A = (1U << COM1A1) | (1U << COM1B1) | (1U << WGM10);
    TCCR1B = (1U << WGM12)  | (1U << CS10);
    OCR1A  = PWM_BASE;
    OCR1B  = PWM_BASE;
}

static void adc_init(void)
{
    /* AVcc reference (5.0V), channel ADC0 (PC0), prescaler=32 -> 500 kHz */
    ADMUX  = (1U << REFS0);
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

static uint16_t clamp_u8(int32_t v)
{
    if (v < PWM_MIN) {
        return (uint16_t)PWM_MIN;
    }
    if (v > PWM_MAX) {
        return (uint16_t)PWM_MAX;
    }
    return (uint16_t)v;
}

int main(void)
{
    int32_t integ    = 0;
    int32_t prev_err = 0;

    pwm_init();
    adc_init();

    /* Discard initial dummy conversion */
    (void)adc_read_ch0();

    for (;;) {
        uint16_t adc = adc_read_ch0();
        int32_t  err = (int32_t)adc - ADC_CENTER;

        int32_t deriv = err - prev_err;
        prev_err = err;

        integ += err;
        if (integ > INTEG_MAX) {
            integ = INTEG_MAX;
        } else if (integ < -INTEG_MAX) {
            integ = -INTEG_MAX;
        }

        int32_t u = (err * KP_Q8 + integ * KI_Q8 + deriv * KD_Q8) >> 8;

        OCR1A = clamp_u8(PWM_BASE - u); /* Left wheel */
        OCR1B = clamp_u8(PWM_BASE + u); /* Right wheel */
    }

    return 0;
}
