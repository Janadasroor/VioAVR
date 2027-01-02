#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/* 50 kHz Fast PWM on PB1 (OC1A): TOP = F_CPU / 50000 - 1 = 319 (320 counts) */
#define PWM_TOP         319U
#define PWM_DUTY_50     160U    /* 50% duty cycle square wave for charge pump */

/*
 * Output divider: 20k / 10k -> Vfb = Vout / 3.
 * With AVcc = 5.0 V, 10-bit ADC:
 *   8.50 V -> 2.833 V -> 580 counts
 * Hysteretic burst window (centered to compensate for burst overshoot):
 *   Turn pump OFF (skip pulses) when ADC >= 579 (~8.48 V)
 *   Turn pump ON  (50 kHz burst) when ADC <= 577 (~8.45 V)
 */
#define VOUT_HIGH_ADC   579U
#define VOUT_LOW_ADC    577U

static void pwm_init(void) {
    /* PB1 (OC1A) as output, initially low */
    DDRB |= (uint8_t)(1U << PB1);
    PORTB &= (uint8_t)~(1U << PB1);

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1, non-inverting on OC1A, prescaler = 1 */
    ICR1 = PWM_TOP;
    OCR1A = PWM_DUTY_50;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void adc_init(void) {
    /* Reference = AVcc (5.0 V), channel 0 (PC0 / ADC0) */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Enable ADC, prescaler = 32 (500 kHz ADC clock @ 16 MHz, ~26 us/conversion) */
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
    uint8_t pump_on = 1U;

    pwm_init();
    adc_init();

    while (1) {
        uint16_t v_adc = adc_read0();

        if (pump_on) {
            if (v_adc >= VOUT_HIGH_ADC) {
                /* Pulse-skipping: disconnect OC1A and hold PB1 low */
                TCCR1A = (uint8_t)(1U << WGM11);
                PORTB &= (uint8_t)~(1U << PB1);
                pump_on = 0U;
            }
        } else {
            if (v_adc <= VOUT_LOW_ADC) {
                /* Re-enable 50 kHz 50% duty burst on OC1A */
                TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
                pump_on = 1U;
            }
        }
    }

    return 0;
}
