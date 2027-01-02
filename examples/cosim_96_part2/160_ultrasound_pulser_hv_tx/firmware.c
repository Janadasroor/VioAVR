/*
 * Medical Diagnostic Ultrasound Bipolar HV Pulser & Echo Time-of-Flight Receiver
 * VioAVR + VioMATRIXC Co-Simulation Example 160 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 CTC Mode 4 @ 100 kHz (10 us exact tick):
 *       t = 1.00..1.06 ms (ticks 100..105): 3-cycle 50 kHz bipolar HV burst
 *         via TX_P (PB0/do8, +24V) and TX_N (PB1/do9, -24V)
 *       t = 1.00..2.00 ms (ticks 100..200): TX ringdown blanking window
 *       t = 2.00..6.00 ms (ticks 200..600): Echo receive window on ADC0 (channel=16)
 *   - Detects returning acoustic echo (|ADC0 - 512| >= 160) around t = 3.5 ms,
 *     latches ECHO_DET (PB2/do10) HIGH, and outputs Time-of-Flight depth PWM
 *     on PB3 (OC2A/do11, Timer2 7.81 kHz Fast PWM).
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define TICK_OCR      159U   /* 16 MHz / (1 * (159 + 1)) = 100.0 kHz (10 us tick) */
#define TX_START_TICK 100U   /* t = 1.00 ms */
#define TX_END_TICK   106U   /* 3 bipolar cycles (6 half-cycles x 10 us = 60 us) */
#define BLANK_END     200U   /* t = 2.00 ms blanking end */
#define MAX_TOF_TICKS 500U   /* 5.00 ms max range for depth PWM scaling */

#define ADC_MID       512L   /* 2.50 V receiver LNA mid-rail */
#define ECHO_TH       160L   /* ±0.78 V echo detection threshold */

static volatile uint16_t tick_cnt = 0U;

ISR(TIMER1_COMPA_vect) {
    uint16_t t = ++tick_cnt;

    if (t >= TX_START_TICK && t < TX_END_TICK) {
        uint8_t half = (uint8_t)(t - TX_START_TICK);
        /* Strictly break-before-make: clear both, then assert active polarity */
        PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1));
        if ((half & 1U) == 0U) {
            PORTB |= (uint8_t)(1U << PB0); /* TX_P (+24 V) */
        } else {
            PORTB |= (uint8_t)(1U << PB1); /* TX_N (-24 V) */
        }
    } else if (t == TX_END_TICK) {
        PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1)); /* Tri-state OFF */
    }
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB0=TX_P, PB1=TX_N, PB2=ECHO_DET, PB3(OC2A)=DEPTH_PWM */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2) | (1U << PB3));
    PORTB = 0U;

    /* Timer1: CTC Mode 4 (TOP = OCR1A = 159), prescaler = 1 -> 10 us exact tick */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    OCR1A  = TICK_OCR;
    TCCR1B = (uint8_t)((1U << WGM12) | (1U << CS10));
    TIMSK1 = (uint8_t)(1U << OCIE1A);

    /* Timer2: Fast PWM Mode 3 (TOP = 0xFF), non-inverting OC2A (PB3), prescaler = 8 (7.81 kHz) */
    TCCR2A = (uint8_t)((1U << COM2A1) | (1U << WGM21) | (1U << WGM20));
    TCCR2B = (uint8_t)(1U << CS21);
    OCR2A  = 0U;

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    uint8_t echo_found = 0U;
    hw_init();
    sei();

    for (;;) {
        uint16_t v_adc = adc_read_ch0();

        cli();
        uint16_t t = tick_cnt;
        sei();

        if (!echo_found && (t >= BLANK_END)) {
            int32_t dv = (int32_t)v_adc - ADC_MID;
            if (dv < 0L) {
                dv = -dv;
            }
            if (dv >= ECHO_TH) {
                echo_found = 1U;
                PORTB |= (uint8_t)(1U << PB2); /* Assert ECHO_DET */

                uint16_t tof = (t > TX_START_TICK) ? (t - TX_START_TICK) : 0U;
                if (tof > MAX_TOF_TICKS) {
                    tof = MAX_TOF_TICKS;
                }
                OCR2A = (uint8_t)(((uint32_t)tof * 255UL) / MAX_TOF_TICKS);
            }
        }
    }
}
