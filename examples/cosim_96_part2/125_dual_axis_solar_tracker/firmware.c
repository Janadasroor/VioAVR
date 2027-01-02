/*
 * Closed-Loop Solar Azimuth Tracker (Dual-LDR Differential Bridge)
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * ADC0 (PC0 / channel 16): v_east = 2.5 + (v_sun - v_panel)
 * ADC1 (PC1 / channel 17): v_west = 2.5 - (v_sun - v_panel)
 *
 * Outputs:
 *   PB0 (do8):  CW slew drive  (increases v_panel toward v_sun)
 *   PB1 (do9):  CCW slew drive (decreases v_panel toward v_sun)
 *   PB2 (do10): LOCKED indicator (HIGH when within deadband hysteresis)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/* Differential error: adc_east - adc_west ≈ 410 counts / V */
#define DB_ENTER_LOCK   8       /* |err| <= ~19.5 mV -> stop & assert LOCKED */
#define DB_EXIT_LOCK    20      /* |err| >= ~49 mV   -> clear LOCKED & slew  */

static volatile uint8_t  g_mux_ch = 0;   /* 0 = ADC0 (east), 1 = ADC1 (west) */
static volatile int16_t  g_east = 512;
static volatile int16_t  g_west = 512;
static volatile uint8_t  g_locked = 0;

static void update_tracker(int16_t east, int16_t west)
{
    int16_t diff = east - west;
    int16_t adiff = (diff < 0) ? (int16_t)(-diff) : diff;

    uint8_t port = (uint8_t)(PORTB & ~((1U << PB0) | (1U << PB1) | (1U << PB2)));

    if (g_locked) {
        if (adiff >= DB_EXIT_LOCK) {
            g_locked = 0;
        }
    } else {
        if (adiff <= DB_ENTER_LOCK) {
            g_locked = 1;
        }
    }

    if (g_locked) {
        /* Within deadband: coast/brake H-bridge and assert LOCKED */
        port |= (uint8_t)(1U << PB2);
    } else if (diff > 0) {
        /* Sun is east of panel -> slew CW */
        port |= (uint8_t)(1U << PB0);
    } else {
        /* Sun is west of panel -> slew CCW */
        port |= (uint8_t)(1U << PB1);
    }

    PORTB = port;
}

ISR(ADC_vect)
{
    int16_t sample = (int16_t)ADC;

    if (g_mux_ch == 0U) {
        g_east = sample;
        g_mux_ch = 1U;
        ADMUX = (uint8_t)((1U << REFS0) | 1U); /* Select ADC1 (PC1) */
    } else {
        g_west = sample;
        g_mux_ch = 0U;
        ADMUX = (uint8_t)(1U << REFS0);        /* Select ADC0 (PC0) */
        update_tracker(g_east, g_west);
    }

    /* Start next conversion */
    ADCSRA |= (uint8_t)(1U << ADSC);
}

static void gpio_init(void)
{
    PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1) | (1U << PB2));
    DDRB  |= (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2));
}

static void adc_init(void)
{
    /* AVCC (5.0 V) reference, start with ADC0 (PC0) */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Prescaler = 32 (500 kHz ADC clock -> 26 us per conversion), interrupt enabled */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADIE) | (1U << ADPS2) | (1U << ADPS0));
    /* Kick off first conversion */
    ADCSRA |= (uint8_t)(1U << ADSC);
}

int main(void)
{
    gpio_init();
    adc_init();
    sei();

    for (;;) {
        /* Closed-loop tracking runs in ISR(ADC_vect) */
    }
}
