#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Pin assignments on PORTB:
 *   PB0 (do8) -> NO_PAN_ERR (latched high when high-Q no-pan ringing detected)
 *   PB1 (do9) -> OC1A 30 kHz quasi-resonant coil drive PWM
 */
#define NO_PAN_ERR_BIT  (1U << PB0)
#define PWM_OUT_BIT     (1U << PB1)

/* 30 kHz Fast PWM on PB1 (OC1A): TOP = ICR1 = 532 (533 counts @ 16 MHz) */
#define PWM_TOP         532U
#define PWM_DUTY        200U    /* ~37.5% duty cycle */

/*
 * Peak ring envelope divider: V_ring / 20 into ADC0 (AVcc = 5.0 V).
 * Trip when peak envelope exceeds 3.0 V (~60 V ring) for 3 consecutive samples.
 */
#define NO_PAN_ADC      614U
#define TRIP_COUNT_REQ  3U

static void pwm_enable(void) {
    ICR1 = PWM_TOP;
    OCR1A = PWM_DUTY;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void pwm_disable(void) {
    TCCR1A = (uint8_t)(1U << WGM11);
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12));
    PORTB &= (uint8_t)~PWM_OUT_BIT;
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    uint8_t fault = 0U;
    uint8_t trip_cnt = 0U;

    DDRB |= (uint8_t)(NO_PAN_ERR_BIT | PWM_OUT_BIT);
    PORTB = 0U;
    adc_init();
    pwm_enable();

    while (1) {
        if (!fault) {
            uint16_t env_adc = adc_read0();
            if (env_adc >= NO_PAN_ADC) {
                trip_cnt++;
                if (trip_cnt >= TRIP_COUNT_REQ) {
                    /* No-pan high-Q ringing detected: shut off heating PWM and latch fault */
                    pwm_disable();
                    PORTB |= NO_PAN_ERR_BIT;
                    fault = 1U;
                }
            } else {
                trip_cnt = 0U;
            }
        }
    }

    return 0;
}
