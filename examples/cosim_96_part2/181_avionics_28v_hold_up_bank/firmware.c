/*
 * MIL-STD-704 Avionics 28V Bus Hold-Up Capacitor Bank Controller
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * ADC0 (PC0 / channel 16): v_load / 10 (28 V -> 2.8 V -> 573 counts)
 * ADC1 (PC1 / channel 17): v_in   / 10 (28 V -> 2.8 V -> 573 counts)
 *
 * Outputs:
 *   PB0 (do8):  SW_DIS     (hold-up discharge regulator enable)
 *   PB1 (do9):  SW_CHG     (boost precharge enable during normal flight)
 *   PB2 (do10): HOLDUP_ACT (hold-up active status flag)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/* V_in / 10 thresholds (AVCC = 5.0 V -> 20.48 counts / V) */
#define VIN_DROP_THR    450      /* < 22.0 V -> trigger hold-up ride-through */
#define VIN_REC_THR     492      /* >= 24.0 V -> restore normal bus mode     */

static volatile uint8_t g_mux_ch = 0;      /* 0 = ADC0 (v_load), 1 = ADC1 (v_in) */
static volatile uint8_t g_holdup = 0;
static volatile uint16_t g_vload_adc = 573;

static inline void apply_mode(uint8_t holdup_active)
{
    if (holdup_active) {
        /* Enable discharge regulator (PB0) & HOLDUP_ACT (PB2); disable charge (PB1) */
        PORTB = (uint8_t)((PORTB & ~(1U << PB1)) | (1U << PB0) | (1U << PB2));
    } else {
        /* Normal flight: disable discharge (PB0) & HOLDUP_ACT (PB2); enable charge (PB1) */
        PORTB = (uint8_t)((PORTB & ~((1U << PB0) | (1U << PB2))) | (1U << PB1));
    }
}

ISR(ADC_vect)
{
    uint16_t sample = ADC;

    if (g_mux_ch == 0U) {
        g_vload_adc = sample;
        g_mux_ch = 1U;
        ADMUX = (uint8_t)((1U << REFS0) | 1U); /* Next: ADC1 (v_in / 10) */
    } else {
        uint16_t vin_adc = sample;
        g_mux_ch = 0U;
        ADMUX = (uint8_t)(1U << REFS0);        /* Next: ADC0 (v_load / 10) */

        if (!g_holdup && vin_adc < VIN_DROP_THR) {
            g_holdup = 1U;
            apply_mode(1U);
        } else if (g_holdup && vin_adc >= VIN_REC_THR) {
            g_holdup = 0U;
            apply_mode(0U);
        }
    }

    /* Start next conversion */
    ADCSRA |= (uint8_t)(1U << ADSC);
}

static void gpio_init(void)
{
    DDRB |= (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2));
    g_holdup = 0U;
    apply_mode(0U);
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
        /* Bus-dropout detection & hold-up control run in ISR(ADC_vect) */
    }
}
