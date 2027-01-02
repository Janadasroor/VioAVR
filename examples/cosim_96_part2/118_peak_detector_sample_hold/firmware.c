#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Controlled Analog Peak-and-Hold Capture Circuit Controller
 * ATmega328P @ 16 MHz
 *
 * - PB0 (do8)  : RST_SW active-high MOSFET reset switch across Chold (100 nF)
 * - PB1 (OC1A, do9) : PEAK_DAC Fast PWM output (62.5 kHz, 8-bit: OCR1A / 256)
 * - ADC0 (PC0, channel=16) : Reads Vhold (0..5V)
 *
 * Windowed Acquisition State Machine:
 *   1. ARMED     : Wait for Vhold > THRESH_ADC (~0.49V)
 *   2. HOLD_WAIT : Hold peak for ~1.8 ms, track max ADC reading
 *   3. LATCH     : Update PEAK_DAC (PB1) with captured peak value
 *   4. RESET     : Pulse RST_SW (PB0) for ~0.5 ms to discharge Chold -> 0V
 *                  then re-arm cleanly for subsequent pulses
 */

#define PWM_TOP          255U    /* 16 MHz / 256 = 62.5 kHz Fast PWM */
#define THRESH_ADC       100U    /* ~0.49 V trigger threshold */
#define RESET_CLEAR_ADC  40U     /* ~0.20 V discharged threshold */
#define HOLD_SAMPLES     34U     /* ~1.8 ms hold window @ ~52 us/sample */
#define RESET_SAMPLES    10U     /* ~0.5 ms reset pulse width */

static void pwm_init(void) {
    DDRB |= (1 << PB1);
    ICR1 = PWM_TOP;
    OCR1A = 0U;
    /* Fast PWM Mode 14 (ICR1 TOP), non-inverting on OC1A */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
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

int main(void) {
    /* PB0 (RST_SW) output, initially LOW (holding enabled) */
    DDRB |= (1 << PB0);
    PORTB &= (uint8_t)~(1 << PB0);

    pwm_init();
    adc_init();

    while (1) {
        /* 1. ARMED: wait for pulse to charge Chold above threshold */
        uint16_t val = adc_read();
        if (val <= THRESH_ADC) {
            continue;
        }

        /* 2. HOLD_WAIT: hold peak value while tracking max ADC code */
        uint16_t peak = val;
        for (uint8_t i = 0; i < HOLD_SAMPLES; i++) {
            uint16_t s = adc_read();
            if (s > peak) {
                peak = s;
            }
        }

        /* 3. LATCH: output captured peak onto PEAK_DAC (PB1 / OC1A) */
        OCR1A = (uint16_t)(peak >> 2);

        /* 4. RESET: pulse PB0 high to clear Chold back to 0V */
        PORTB |= (1 << PB0);
        for (uint8_t i = 0; i < RESET_SAMPLES; i++) {
            (void)adc_read();
        }
        PORTB &= (uint8_t)~(1 << PB0);

        /* Wait until reset is verified complete before re-arming */
        while (adc_read() > RESET_CLEAR_ADC) {
            /* wait for discharge */
        }
    }

    return 0;
}
