#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * TPMS MEMS Wheatstone Bridge & Rapid-Leak Warning Controller
 * ATmega328P @ 16 MHz
 *
 * - ADC0 (PC0, channel=16) : Instrumentation amplifier output v_psi (0.1 V / PSI)
 *     35 PSI normal   -> 3.50 V -> ADC ~717
 *     26 PSI warning  -> 2.60 V -> ADC ~532
 *     18 PSI puncture -> 1.80 V -> ADC ~369
 * - PB0 (do8)  : LOW_PSI_WARN (asserted when v_psi < 2.60 V)
 * - PB1 (do9)  : RAPID_LEAK   (asserted when drop rate exceeds ~1.0 PSI / ms)
 * - PB2 (OC1B, do10) : 10 kHz RF alert burst (Timer1 CTC hardware toggle)
 */

#define LOW_PSI_ADC      532U    /* 2.60 V = 26 PSI @ 5.0 V AVcc */
#define LEAK_DROP_ADC    20      /* ~1.0 PSI drop per ~1 ms sampling interval */
#define RF_OCR1A         799U    /* 16 MHz / (2 * (799 + 1)) = 10.0 kHz */

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static void rf_burst_on(void) {
    /* Timer1 CTC Mode 4 (OCR1A TOP), toggle OC1B (PB2) every 50 us -> 10.0 kHz */
    OCR1A = RF_OCR1A;
    OCR1B = RF_OCR1A;
    TCCR1A = (1 << COM1B0);
    TCCR1B = (1 << WGM12) | (1 << CS10);
}

int main(void) {
    uint8_t low_psi = 0U;
    uint8_t rapid_leak = 0U;
    uint8_t rf_on = 0U;

    /* PB0 (LOW_PSI_WARN), PB1 (RAPID_LEAK), PB2 (RF_OUT) as outputs, all LOW */
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2);
    PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1) | (1 << PB2));

    adc_init();

    int16_t prev_adc = (int16_t)adc_read();

    while (1) {
        _delay_us(950);
        int16_t cur_adc = (int16_t)adc_read();
        int16_t drop = prev_adc - cur_adc;
        prev_adc = cur_adc;

        /* Rapid pressure-drop rate detection (dP/dt) */
        if (!rapid_leak && drop > LEAK_DROP_ADC) {
            rapid_leak = 1U;
            PORTB |= (1 << PB1);
        }

        /* Absolute low-pressure threshold (< 2.60 V / 26 PSI) */
        if (!low_psi && cur_adc < (int16_t)LOW_PSI_ADC) {
            low_psi = 1U;
            PORTB |= (1 << PB0);
        }

        /* Activate 10 kHz RF alert burst on either fault */
        if (!rf_on && (rapid_leak || low_psi)) {
            rf_on = 1U;
            rf_burst_on();
        }
    }

    return 0;
}
