/*
 * Automotive Dynamic Headlight Auto-Leveling Actuator
 * (Suspension Pitch Compensation via H-Bridge Servo)
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * ADC0 (PC0 / channel 16): Rear suspension pitch sensor v_susp (2.5 V -> 3.8 V).
 * ADC1 (PC1 / channel 17): Headlight reflector angle sensor v_beam.
 * Goal: Hold net road beam angle v_road = v_susp - v_beam near 0 V.
 *
 * Outputs:
 *   PB0 (do8):  UP drive   (increases v_beam toward v_susp)
 *   PB1 (do9):  DOWN drive (decreases v_beam toward v_susp)
 *   PB2 (do10): LEVELED indicator (HIGH when within deadband hysteresis)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/* Error: adc_susp - adc_beam ≈ 204.8 counts / V */
#define DB_ENTER_LVL    5       /* |err| <= ~24 mV -> stop & assert LEVELED */
#define DB_EXIT_LVL     12      /* |err| >= ~59 mV -> clear LEVELED & slew  */

static volatile uint8_t g_mux_ch = 0;   /* 0 = ADC0 (susp), 1 = ADC1 (beam) */
static volatile int16_t g_susp = 512;
static volatile int16_t g_beam = 512;
static volatile uint8_t g_leveled = 0;

static void update_actuator(int16_t susp, int16_t beam)
{
    int16_t err = susp - beam;
    int16_t aerr = (err < 0) ? (int16_t)(-err) : err;

    uint8_t port = (uint8_t)(PORTB & ~((1U << PB0) | (1U << PB1) | (1U << PB2)));

    if (g_leveled) {
        if (aerr >= DB_EXIT_LVL) {
            g_leveled = 0;
        }
    } else {
        if (aerr <= DB_ENTER_LVL) {
            g_leveled = 1;
        }
    }

    if (g_leveled) {
        port |= (uint8_t)(1U << PB2); /* LEVELED */
    } else if (err > 0) {
        port |= (uint8_t)(1U << PB0); /* UP */
    } else {
        port |= (uint8_t)(1U << PB1); /* DOWN */
    }

    PORTB = port;
}

ISR(ADC_vect)
{
    int16_t sample = (int16_t)ADC;

    if (g_mux_ch == 0U) {
        g_susp = sample;
        g_mux_ch = 1U;
        ADMUX = (uint8_t)((1U << REFS0) | 1U); /* Select ADC1 (PC1) */
    } else {
        g_beam = sample;
        g_mux_ch = 0U;
        ADMUX = (uint8_t)(1U << REFS0);        /* Select ADC0 (PC0) */
        update_actuator(g_susp, g_beam);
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
    /* AVCC (5.0 V) reference, start on ADC0 (PC0) */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Prescaler = 32 (500 kHz ADC clock -> 26 us per conversion) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADIE) | (1U << ADPS2) | (1U << ADPS0));
    /* Start first conversion */
    ADCSRA |= (uint8_t)(1U << ADSC);
}

int main(void)
{
    gpio_init();
    adc_init();
    sei();

    for (;;) {
        /* Auto-leveling loop runs in ISR(ADC_vect) */
    }
}
