/*
 * DC Bus Pre-Charge Resistor & Bypass Relay Soft-Start Controller
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Input:
 *   ADC0 (PC0, channel 16): V_cap / 12 (48 V -> 4.00 V, 43.2 V -> 3.60 V)
 *
 * Outputs:
 *   PB0 (do8): Main bypass relay control (HIGH = closed)
 *   PB1 (do9): READY indicator (HIGH once pre-charge complete)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define RELAY_bm       (1U << PB0)
#define READY_bm       (1U << PB1)

/* 43.2 V / 12 = 3.60 V -> 3.60 / 5.00 * 1024 = 737.28 -> 737 counts */
#define PRECHARGE_THR  737U

static volatile uint8_t g_ready = 0;

ISR(ADC_vect)
{
    uint16_t adc = ADC;

    if (!g_ready && (adc >= PRECHARGE_THR)) {
        g_ready = 1;
        PORTB |= (uint8_t)(RELAY_bm | READY_bm);
    }
}

static void gpio_init(void)
{
    PORTB &= (uint8_t)~(RELAY_bm | READY_bm);
    DDRB  |= (uint8_t)(RELAY_bm | READY_bm);
}

static void adc_init(void)
{
    ADMUX  = (uint8_t)(1U << REFS0);  /* AVCC = 5 V reference, channel ADC0 */
    ADCSRB = 0;                       /* Free-running auto-trigger */

    /* Prescaler = 32 (500 kHz -> 26 us/conversion), interrupt enabled */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADSC) | (1U << ADATE) |
                       (1U << ADIE) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void)
{
    gpio_init();
    adc_init();
    sei();

    for (;;) {
        /* Pre-charge monitoring runs in ISR(ADC_vect) */
    }
}
