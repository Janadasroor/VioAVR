#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Smart Thermoelectric (Peltier) Mini-Fridge Controller (ATmega328P)
 * - ADC0 (PC0): Cabinet temperature sensor (100 mV/C, 0.50V = 5C setpoint)
 * - ADC1 (PC1): TEC current sense (1.0 V/A, 3.5V = 3.5A current limit)
 * - PB1 (OC1A, do9): 62.5 kHz Fast PWM to LC-filtered TEC buck stage
 * - PB0 (do8): Heat-sink cooling fan enable (active high when TEC active)
 * - PB2 (do10): COLD_OK indicator (high when cabinet temp <= 7.5C / 0.75V)
 * - PB3 (do11): OC_LIMIT indicator (high when current limiting active)
 */

#define TEMP_SETPOINT_ADC   102   /* 0.50V / 5.0V * 1024 = 102 (5.0 C) */
#define COLD_OK_THRESH_ADC  154   /* 0.75V / 5.0V * 1024 = 154 (7.5 C) */
#define I_LIMIT_ADC         717   /* 3.50V / 5.0V * 1024 = 717 (3.5 A) */

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    /* PB0 (Fan), PB1 (OC1A TEC PWM), PB2 (COLD_OK), PB3 (OC_LIMIT) outputs */
    DDRB |= (1U << PB0) | (1U << PB1) | (1U << PB2) | (1U << PB3);

    /* Timer1 8-bit Fast PWM on OC1A (PB1), non-inverting, prescaler = 1 (62.5 kHz) */
    TCCR1A = (1U << COM1A1) | (1U << WGM10);
    TCCR1B = (1U << WGM12) | (1U << CS10);
    OCR1A = 220;

    /* ADC enable, prescaler = 32 (500 kHz ADC clock) */
    ADMUX = (1U << REFS0);
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0);

    int32_t integ = 160L << 8;

    while (1) {
        uint16_t temp_adc = adc_read(0);
        uint16_t curr_adc = adc_read(1);

        /* Error > 0 when cabinet is warmer than 5C setpoint */
        int32_t err = (int32_t)temp_adc - (int32_t)TEMP_SETPOINT_ADC;

        /* PI control */
        integ += err * 8L;
        if (integ < 0L) integ = 0L;
        if (integ > (248L << 8)) integ = (248L << 8);

        int32_t duty = (err * 4L) + (integ >> 8);
        if (duty < 0L) duty = 0L;
        if (duty > 248L) duty = 248L;

        /* Over-current foldback protection */
        if (curr_adc > I_LIMIT_ADC) {
            int32_t excess = (int32_t)(curr_adc - I_LIMIT_ADC);
            duty -= excess * 2L;
            if (duty < 20L) duty = 20L;
            PORTB |= (1U << PB3);
        } else {
            PORTB &= (uint8_t)~(1U << PB3);
        }

        OCR1A = (uint16_t)duty;

        /* Fan runs whenever TEC drive > 10% */
        if (duty > 25L) {
            PORTB |= (1U << PB0);
        } else {
            PORTB &= (uint8_t)~(1U << PB0);
        }

        /* COLD_OK indicator when cabinet reaches <= 7.5C */
        if (temp_adc <= COLD_OK_THRESH_ADC) {
            PORTB |= (1U << PB2);
        } else {
            PORTB &= (uint8_t)~(1U << PB2);
        }
    }

    return 0;
}
