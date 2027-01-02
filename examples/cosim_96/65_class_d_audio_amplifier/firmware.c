/*
 * Digital Class-D Full-Bridge Audio Amplifier (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 65
 *
 * Outputs:
 *   - PB1 (OC1A, do9):  62.5 kHz Fast PWM (non-inverting, Leg P)
 *   - PB2 (OC1B, do10): 62.5 kHz Fast PWM (inverting, Leg N — complementary)
 *   - PB3 (do11):       Sample-loop heartbeat
 * Input:
 *   - ADC0 (PC0):       1 kHz audio input (2.5 V +/- 1.5 V) -> mapped to 8-bit duty
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP    255U    /* 16 MHz / (1 * 256) = 62.5 kHz Fast PWM */
#define MIN_DUTY   12U     /* Protect against extreme edge collapse */
#define MAX_DUTY   243U

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB1 (OC1A), PB2 (OC1B), PB3 (heartbeat) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB2) | (1U << PB3));
    PORTB = 0U;

    /* Timer1: Mode 14 (Fast PWM, TOP = ICR1 = 255), prescaler = 1 -> 62.5 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 128U;
    OCR1B  = 128U;

    /* Non-inverting OC1A (PB1), inverting OC1B (PB2) for bipolar AD modulation */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    hw_init();

    for (;;) {
        uint16_t sample = adc_read_ch0();
        uint16_t duty   = sample >> 2; /* 10-bit ADC -> 8-bit PWM duty */
        if (duty < MIN_DUTY) {
            duty = MIN_DUTY;
        } else if (duty > MAX_DUTY) {
            duty = MAX_DUTY;
        }

        OCR1A = duty;
        OCR1B = duty;
        PINB  = (uint8_t)(1U << PB3); /* Heartbeat */
    }
}
