#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdint.h>

/*
 * Example 46: High-Voltage Photoflash Capacitor Flyback Charger (3.7V -> 150V)
 * - Timer1 Fast PWM (Mode 14, ICR1=319 -> 50 kHz) on PB1 (OC1A, do9)
 * - ADC0 (PC0, channel=16) senses V_cap / 50 (3.0V at 150V -> ADC ~ 614)
 * - PB0 (do8) asserts FLASH_READY HIGH once V_cap >= 150V
 * - Hysteretic regulation: stop PWM at >= 150V (614), resume at <= 145V (594)
 */

#define PWM_TOP         319U
#define CHARGE_DUTY     224U  /* 70% duty cycle for fast flyback charge */
#define ADC_TARGET_HI   614U  /* 3.00V -> 150.0V */
#define ADC_TARGET_LO   594U  /* 2.90V -> 145.0V */

static uint16_t adc_read_ch0(void) {
    ADMUX = (1U << REFS0); /* AVcc = 5V, ADC0 */
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    /* PB0 = FLASH_READY, PB1 = OC1A flyback PWM */
    DDRB = (1U << PB0) | (1U << PB1);
    PORTB = 0;

    /* ADC enable, prescaler 64 (250 kHz ADC clock) */
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS1);
    (void)adc_read_ch0();

    /* Timer1 Fast PWM Mode 14 (TOP = ICR1), non-inverting OC1A, prescaler = 1 */
    ICR1 = PWM_TOP;
    OCR1A = CHARGE_DUTY;
    TCCR1A = (1U << COM1A1) | (1U << WGM11);
    TCCR1B = (1U << WGM13) | (1U << WGM12) | (1U << CS10);

    uint8_t charging = 1U;
    uint8_t ready = 0U;

    for (;;) {
        uint16_t v_adc = adc_read_ch0();

        if (charging) {
            if (v_adc >= ADC_TARGET_HI) {
                charging = 0U;
                ready = 1U;
                OCR1A = 0U;
                TCCR1A &= (uint8_t)~(1U << COM1A1);
                PORTB &= (uint8_t)~(1U << PB1);
                PORTB |= (1U << PB0);
            }
        } else {
            if (v_adc <= ADC_TARGET_LO) {
                charging = 1U;
                OCR1A = CHARGE_DUTY;
                TCCR1A |= (1U << COM1A1);
            }
        }

        if (ready) {
            PORTB |= (1U << PB0);
        }
    }

    return 0;
}
