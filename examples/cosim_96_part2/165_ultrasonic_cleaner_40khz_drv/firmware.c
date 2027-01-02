/*
 * 40 kHz Ultrasonic Cleaner Auto-Resonance Frequency-Tracking Driver
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Timer1 Mode 10 (Phase-Correct PWM, TOP = ICR1, prescaler = 1):
 *   f_pwm = 16 MHz / (2 * ICR1)
 *   OC1A (PB1 / do9):  High-side gate (SW_HS), non-inverting
 *   OC1B (PB2 / do10): Low-side gate  (SW_LS), inverting (complementary)
 *
 * Sweeps ICR1 from 176 (~45.5 kHz) to 228 (~35.1 kHz) in steps of 2
 * (~0..5.4 ms, 200 us per step). Tracks peak rectified transducer current
 * on ADC0 (PC0 / channel 16), then locks ICR1 to the resonant peak and
 * asserts RES_LOCK (PB0 / do8).
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define ICR_START       176U     /* 16 MHz / (2 * 176) = 45.45 kHz */
#define ICR_END         228U     /* 16 MHz / (2 * 228) = 35.09 kHz */
#define ICR_STEP        2U
#define DEADTIME_TICKS  2U       /* ~125 ns deadtime */

static volatile uint16_t g_icr = ICR_START;
static volatile uint16_t g_best_icr = 200U;
static volatile uint16_t g_best_adc = 0;
static volatile uint8_t  g_locked = 0;

static inline void pwm_set_freq(uint16_t icr)
{
    uint16_t half = (uint16_t)(icr >> 1);
    ICR1  = icr;
    OCR1A = (uint16_t)(half - DEADTIME_TICKS); /* High-side */
    OCR1B = (uint16_t)(half + DEADTIME_TICKS); /* Low-side  */
}

ISR(TIMER0_COMPA_vect)
{
    if (g_locked) {
        return;
    }

    uint16_t adc = ADC;
    if (adc > g_best_adc) {
        g_best_adc = adc;
        g_best_icr = g_icr;
    }

    uint16_t next_icr = (uint16_t)(g_icr + ICR_STEP);
    if (next_icr > ICR_END) {
        /* Sweep complete: lock to detected resonance and assert RES_LOCK */
        g_locked = 1U;
        g_icr = g_best_icr;
        pwm_set_freq(g_best_icr);
        PORTB |= (uint8_t)(1U << PB0); /* RES_LOCK (do8) HIGH */
    } else {
        g_icr = next_icr;
        pwm_set_freq(next_icr);
    }
}

static void pwm_init(void)
{
    /* PB0 (RES_LOCK), PB1 (OC1A / HS), PB2 (OC1B / LS) as outputs */
    PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1) | (1U << PB2));
    DDRB  |= (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2));

    pwm_set_freq(ICR_START);

    /* Mode 10: Phase Correct PWM, TOP = ICR1; OC1A non-inv, OC1B inv */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));
}

static void adc_init(void)
{
    /* AVCC (5.0 V) reference, ADC0 (PC0), right-adjusted */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Free-running auto-trigger (ADTS2:0 = 000) */
    ADCSRB = 0;
    /* Prescaler = 32 (500 kHz ADC clock -> 26 us per conversion) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADSC) | (1U << ADATE) |
                       (1U << ADPS2) | (1U << ADPS0));
}

static void timer0_init(void)
{
    /* CTC mode, prescaler = 64 -> 250 kHz; OCR0A = 49 -> 200 us tick (5 kHz) */
    TCCR0A = (uint8_t)(1U << WGM01);
    OCR0A  = 49U;
    TIMSK0 = (uint8_t)(1U << OCIE0A);
    TCCR0B = (uint8_t)((1U << CS01) | (1U << CS00));
}

int main(void)
{
    pwm_init();
    adc_init();
    timer0_init();
    sei();

    for (;;) {
        /* Frequency sweep & resonance lock run in TIMER0_COMPA_vect */
    }
}
