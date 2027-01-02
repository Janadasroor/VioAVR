#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Smart Electric Kettle with Boil Plateau Detection (dT/dt ~ 0) & Auto Shut-Off
 *
 * Scaling:
 *   Thermal node: 1.0 V = 25 C (0.8 V = 20 C ambient, 4.0 V = 100 C boiling)
 *   ADC0 (PC0, channel 16) with AVcc = 5.0 V reference:
 *     97 C = 3.88 V -> ADC = 795 counts
 *
 * Outputs:
 *   PB0 (do8): Heater relay control (1 = ON, 0 = OFF)
 *   PB1 (do9): BOIL_DONE LED (1 = boil detected & shut off)
 *
 * Timing:
 *   Timer0 CTC @ 100 us tick (prescaler 64, OCR0A = 24 -> 4 us * 25 = 100 us)
 *   Sustained boiling plateau: 15 consecutive ticks (1.5 ms) with
 *     ADC >= 795 (~97 C) AND |dADC| <= 4 counts / 100 us (dT/dt ~ 0).
 */

#define BOIL_ADC_THRESH     795U    /* ~3.88 V = 97 C */
#define PLATEAU_DELTA_MAX   4       /* near-zero dT/dt per 100 us sample */
#define PLATEAU_TICKS_REQ   15U     /* 15 * 100 us = 1.5 ms */

static void adc_init(void)
{
    /* AVcc reference (REFS0=1), channel 0 (MUX=0) */
    ADMUX = (1U << REFS0);
    /* Enable ADC, prescaler = 32 (500 kHz -> ~26 us conversion) */
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0);
}

static uint16_t adc_read(void)
{
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static void timer0_init_100us(void)
{
    TCCR0A = (1U << WGM01);                /* CTC mode */
    OCR0A = 24U;                           /* (16 MHz / 64) / 25 = 10 kHz (100 us) */
    TCNT0 = 0U;
    TIFR0 = (1U << OCF0A);
    TCCR0B = (1U << CS01) | (1U << CS00);  /* prescaler = 64 */
}

int main(void)
{
    /* Configure PB0 (heater relay) and PB1 (BOIL_DONE LED) as outputs */
    DDRB |= (1U << PB0) | (1U << PB1);
    PORTB = (1U << PB0);   /* Heater ON, BOIL_DONE OFF */

    adc_init();
    timer0_init_100us();

    uint16_t prev_adc = adc_read();
    uint8_t plateau_ticks = 0U;
    uint8_t boil_done = 0U;

    for (;;) {
        /* Wait for next 100 us sample tick */
        while ((TIFR0 & (1U << OCF0A)) == 0U) {
            /* spin */
        }
        TIFR0 = (1U << OCF0A);

        if (boil_done) {
            continue;
        }

        uint16_t curr_adc = adc_read();
        int16_t diff = (int16_t)curr_adc - (int16_t)prev_adc;
        if (diff < 0) {
            diff = -diff;
        }
        prev_adc = curr_adc;

        if ((curr_adc >= BOIL_ADC_THRESH) && (diff <= PLATEAU_DELTA_MAX)) {
            plateau_ticks++;
            if (plateau_ticks >= PLATEAU_TICKS_REQ) {
                /* Boil plateau confirmed: turn heater OFF, assert BOIL_DONE LED */
                PORTB &= ~(1U << PB0);
                PORTB |= (1U << PB1);
                boil_done = 1U;
            }
        } else {
            plateau_ticks = 0U;
        }
    }
}
