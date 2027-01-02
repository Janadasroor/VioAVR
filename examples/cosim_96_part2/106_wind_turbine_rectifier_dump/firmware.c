#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Small Wind Turbine 3-Phase Rectifier & PWM Dump-Load Overvoltage Brake
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 3999) on PB1 (OC1A / do9): 4 kHz
 * - GUST_BRAKE digital indicator/brake output on PB0 (do8)
 * - ADC0 (PC0, channel=16 via avr_adc_bridge) samples Vbus / 6 (50k / 10k divider):
 *     14.5 V -> 2.417 V -> ~495 ADC counts (AVcc = 5.0 V)
 *     15.5 V -> 2.583 V -> ~529 ADC counts
 * - Keeps dump load OFF when Vbus < 14.5 V, and proportionally ramps dump PWM duty
 *   from 0% to 100% across 14.5 V .. 15.5 V to clamp the DC bus during a wind gust.
 */

#define PWM_TOP         3999U   /* 16 MHz / (1 * (3999 + 1)) = 4 kHz */
#define ADC_BRAKE_ON    495U    /* 14.5 V / 6 / 5.0 V * 1024 = 494.9 */
#define ADC_BRAKE_OFF   488U    /* 14.3 V hysteresis release threshold */
#define ADC_BRAKE_FULL  529U    /* 15.5 V / 6 / 5.0 V * 1024 = 529.1 */
#define ADC_BRAKE_SPAN  (ADC_BRAKE_FULL - ADC_BRAKE_ON)

static void gpio_init(void) {
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= ~(1 << PB0);
}

static void pwm_init(void) {
    ICR1 = PWM_TOP;
    OCR1A = 0;
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    /* AVcc reference (5.0 V), ADC0 (PC0) */
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler 64 -> 250 kHz ADC clock (~52 us/sample) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    gpio_init();
    pwm_init();
    adc_init();

    uint8_t brake_active = 0;

    while (1) {
        uint16_t sample = adc_read();

        if (!brake_active && sample >= ADC_BRAKE_ON) {
            brake_active = 1;
        } else if (brake_active && sample < ADC_BRAKE_OFF) {
            brake_active = 0;
        }

        if (!brake_active) {
            PORTB &= ~(1 << PB0);
            OCR1A = 0;
        } else {
            PORTB |= (1 << PB0);
            if (sample <= ADC_BRAKE_ON) {
                OCR1A = 0;
            } else if (sample >= ADC_BRAKE_FULL) {
                OCR1A = PWM_TOP;
            } else {
                uint32_t duty = ((uint32_t)(sample - ADC_BRAKE_ON) * PWM_TOP) / ADC_BRAKE_SPAN;
                OCR1A = (uint16_t)duty;
            }
        }
    }

    return 0;
}
