/*
 * Precision Reciprocal Digital Frequency Counter
 * VioAVR + VioMATRIXC Co-Simulation Example 119 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Rising-edge period capture on PD2 (INT0 / di26) from Schmitt trigger front-end
 *   - Timer1 runs at 2 MHz (prescaler = 8, 0.5 us tick) in Mode 14 Fast PWM:
 *       TOP = ICR1 = 399 -> 5 kHz PWM (200 us overflow period) on PB1 (OC1A / do9)
 *       Linear F-to-V readout: 1.0 V / kHz (0..5 kHz -> 0..5 V)
 *         1.0 kHz -> OCR1A =  80 (20% duty -> 1.00 V)
 *         2.5 kHz -> OCR1A = 200 (50% duty -> 2.50 V)
 *   - PB0 (do8) asserts HI_FREQ high when measured frequency > 1800 Hz
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define TIMER_FREQ_HZ   2000000UL   /* 16 MHz / 8 prescaler */
#define PWM_TOP         399U        /* 400 ticks -> 200 us period (5 kHz PWM) */
#define PWM_PERIOD_TKS  400UL
#define F_FULLSCALE_HZ  5000UL      /* 1.0 V/kHz linear DAC readout */
#define HI_FREQ_TH_HZ   1800UL

static volatile uint32_t ovf_count   = 0UL;
static volatile uint32_t last_ticks  = 0UL;
static volatile uint32_t period_tks  = 0UL;
static volatile uint8_t  have_first  = 0U;
static volatile uint8_t  new_sample  = 0U;

ISR(TIMER1_OVF_vect) {
    ovf_count++;
}

ISR(INT0_vect) {
    uint16_t t = TCNT1;
    uint32_t o = ovf_count;
    /* Handle pending Timer1 overflow racing with INT0 */
    if ((TIFR1 & (1U << TOV1)) && (t < (PWM_TOP / 2U))) {
        o++;
    }
    uint32_t now = (o * PWM_PERIOD_TKS) + (uint32_t)t;

    if (have_first) {
        uint32_t dt = now - last_ticks;
        if (dt > 50UL) {
            period_tks = dt;
            new_sample = 1U;
        }
    } else {
        have_first = 1U;
    }
    last_ticks = now;
}

static void hw_init(void) {
    /* PB0 (HI_FREQ, do8) and PB1 (OC1A PWM DAC, do9) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* PD2 (INT0, di26) as input */
    DDRD &= (uint8_t)~(1U << PD2);

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1 = 399 (5 kHz), prescaler = 8 (2 MHz) */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS11));
    TIMSK1 = (uint8_t)(1U << TOIE1);

    /* INT0 rising-edge trigger */
    EICRA = (uint8_t)((1U << ISC01) | (1U << ISC00));
    EIMSK = (uint8_t)(1U << INT0);
}

int main(void) {
    hw_init();
    sei();

    for (;;) {
        if (new_sample) {
            uint32_t dt;
            cli();
            dt = period_tks;
            new_sample = 0U;
            sei();

            if (dt > 0UL) {
                uint32_t freq_hz = TIMER_FREQ_HZ / dt;
                uint32_t ocr = (freq_hz * PWM_PERIOD_TKS) / F_FULLSCALE_HZ;
                if (ocr > PWM_TOP) {
                    ocr = PWM_TOP;
                }
                OCR1A = (uint16_t)ocr;

                if (freq_hz > HI_FREQ_TH_HZ) {
                    PORTB |= (uint8_t)(1U << PB0); /* Assert HI_FREQ (do8) */
                } else {
                    PORTB &= (uint8_t)~(1U << PB0);
                }
            }
        }
    }

    return 0;
}
