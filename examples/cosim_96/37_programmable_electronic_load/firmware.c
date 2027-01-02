#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Closed-Loop Constant-Current (CC) Programmable Electronic Load
 * MCU: ATmega328P @ 16 MHz
 *
 * PWM DAC output : PB1 (OC1A), Timer1 8-bit Fast PWM mode 5 (62.5 kHz)
 * Current sense  : PC0 (ADC0), 0.5 ohm shunt (0.5V @ 1.0A, 1.0V @ 2.0A)
 * Current setpt  : PC1 (ADC1), 0.5V = 1.0A, 1.0V = 2.0A
 */

#define DUTY_MIN         0
#define DUTY_MAX         255

/* Fixed-point PI gains (scaled by 256) */
#define KP_Q8            64     /* 0.250 ticks / ADC count */
#define KI_Q8            48     /* 0.188 ticks / (ADC count * sample) */
#define INTEG_MAX        ((int32_t)DUTY_MAX * 256 / KI_Q8)

static void pwm_init(void)
{
    /* PB1 (OC1A) as output */
    DDRB |= (1U << DDB1);

    /* Fast PWM 8-bit (mode 5: WGM12=1, WGM10=1), non-inverting OC1A, prescaler=1 -> 62.5 kHz */
    TCCR1A = (1U << COM1A1) | (1U << WGM10);
    TCCR1B = (1U << WGM12) | (1U << CS10);
    OCR1A  = 0U;
}

static void adc_init(void)
{
    /* AVcc reference (5.0V), prescaler 32 -> 500 kHz ADC clock (~26 us/conv) */
    ADMUX  = (1U << REFS0);
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0);
}

static uint16_t adc_read(uint8_t ch)
{
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

int main(void)
{
    int32_t integ = 0;

    pwm_init();
    adc_init();

    /* Discard initial dummy conversion */
    (void)adc_read(0U);

    for (;;) {
        uint16_t i_fb  = adc_read(0U); /* ADC0: shunt voltage (0.5 ohm) */
        uint16_t i_ref = adc_read(1U); /* ADC1: current setpoint */

        int32_t err = (int32_t)i_ref - (int32_t)i_fb;

        /* Integral accumulation with anti-windup clamp */
        integ += err;
        if (integ > INTEG_MAX) {
            integ = INTEG_MAX;
        } else if (integ < 0) {
            integ = 0;
        }

        int32_t duty = (err * KP_Q8 + integ * KI_Q8) >> 8;
        if (duty < DUTY_MIN) {
            duty = DUTY_MIN;
        } else if (duty > DUTY_MAX) {
            duty = DUTY_MAX;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
