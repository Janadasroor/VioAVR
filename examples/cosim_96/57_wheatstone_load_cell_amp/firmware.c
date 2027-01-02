/*
 * Wheatstone Bridge Load-Cell Instrumentation Amp & Digital Tare Scale (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 57
 *
 * Outputs:
 *   - PB1 (OC1A, do9): Timer1 62.5 kHz Fast PWM DAC (0.5 V/kg after RC filter:
 *                      0.00 V @ 0 kg, 1.25 V @ 2.5 kg, 2.50 V @ 5.0 kg)
 *   - PB0 (do8):       OVERLOAD flag (HIGH when weight > 4.5 kg)
 * Input:
 *   - ADC0 (PC0):      Instrumentation amp output (G = 200, V_ref = 0.5 V)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP          255U    /* 16 MHz / (1 * 256) = 62.5 kHz Fast PWM */
#define AVG_SAMPLES      16U     /* 16-sample moving average */
#define CAL_SCALE_Q8     50L     /* ~64 counts / 329 delta => 0.50 V/kg */
#define OVERLOAD_DELTA   590L    /* > 4.5 kg (2.25 V DAC) overload threshold */

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB0 (OVERLOAD flag), PB1 (OC1A PWM DAC) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* Timer1: Mode 14 (Fast PWM, TOP = ICR1 = 255), prescaler = 8 -> 7.81 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS11));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    hw_init();

    /* Discard initial settling reads, then auto-tare inside 0..2 ms window */
    for (uint8_t i = 0U; i < 2U; i++) {
        (void)adc_read_ch0();
    }
    uint32_t tare_sum = 0UL;
    for (uint8_t i = 0U; i < 4U; i++) {
        tare_sum += adc_read_ch0();
    }
    uint16_t tare_counts = (uint16_t)(tare_sum >> 2);

    /* Seed 16-sample sliding-window moving average ring buffer */
    uint16_t ring[AVG_SAMPLES];
    uint32_t win_sum = (uint32_t)tare_counts * AVG_SAMPLES;
    for (uint8_t i = 0U; i < AVG_SAMPLES; i++) {
        ring[i] = tare_counts;
    }
    uint8_t idx = 0U;

    for (;;) {
        uint16_t sample = adc_read_ch0();
        win_sum -= ring[idx];
        ring[idx] = sample;
        win_sum += sample;
        idx = (uint8_t)((idx + 1U) & 0x0FU);

        uint16_t avg   = (uint16_t)(win_sum >> 4);
        int32_t  delta = (int32_t)avg - (int32_t)tare_counts;
        if (delta < 0L) {
            delta = 0L;
        }

        int32_t pwm = (delta * CAL_SCALE_Q8) >> 8;
        if (pwm > (int32_t)PWM_TOP) {
            pwm = (int32_t)PWM_TOP;
        }
        OCR1A = (uint16_t)pwm;

        if (delta > OVERLOAD_DELTA) {
            PORTB |= (uint8_t)(1U << PB0);  /* Assert OVERLOAD */
        } else {
            PORTB &= (uint8_t)~(1U << PB0); /* Clear OVERLOAD */
        }
    }
}
