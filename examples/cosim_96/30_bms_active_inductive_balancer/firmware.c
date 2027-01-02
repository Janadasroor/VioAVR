/*
 * 2-Cell Active Inductive Charge-Shuttle Battery Balancer
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Inputs:
 *   ADC0 (PC0, channel 16): Bottom cell voltage V_bot (0..5 V)
 *   ADC1 (PC1, channel 17): Top cell voltage V_top (differential B-source)
 *
 * Outputs (Timer1 Phase-Correct PWM, Mode 10, TOP=ICR1=267 -> ~30 kHz):
 *   PB1 (OC1A, do9):  Top switch (shuttles charge from C_top -> L -> C_bot)
 *   PB2 (OC1B, do10): Bottom switch (shuttles charge from C_bot -> L -> C_top)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP        267U   /* 16 MHz / (2 * 1 * 267) = 29.96 kHz (~30 kHz) */
#define SHUTTLE_DUTY   120U   /* ~45% duty (DCM safe for 100 uH @ 30 kHz) */
#define THRESH_COUNTS  4      /* ~19.5 mV (~20 mV) at 5.0 V / 1024 */

static volatile uint8_t  g_mux_ch = 0;
static volatile int16_t  g_vbot   = 0;

static inline void balancer_drive(int16_t vtop, int16_t vbot)
{
    int16_t diff = vtop - vbot;

    if (diff > THRESH_COUNTS) {
        /* C_top higher: pulse top switch (PB1 / OC1A) */
        OCR1B = 0;
        OCR1A = SHUTTLE_DUTY;
    } else if (diff < -THRESH_COUNTS) {
        /* C_bot higher: pulse bottom switch (PB2 / OC1B) */
        OCR1A = 0;
        OCR1B = SHUTTLE_DUTY;
    } else {
        /* Balanced within deadband */
        OCR1A = 0;
        OCR1B = 0;
    }
}

ISR(ADC_vect)
{
    int16_t val = (int16_t)ADC;

    if (g_mux_ch == 0) {
        g_vbot = val;
        g_mux_ch = 1;
        ADMUX = (uint8_t)((1U << REFS0) | 1U);  /* Switch to ADC1 (V_top) */
    } else {
        balancer_drive(val, g_vbot);
        g_mux_ch = 0;
        ADMUX = (uint8_t)(1U << REFS0);         /* Switch to ADC0 (V_bot) */
    }

    ADCSRA |= (uint8_t)(1U << ADSC);
}

static void pwm_init(void)
{
    PORTB &= (uint8_t)~((1U << PB1) | (1U << PB2));
    DDRB  |= (uint8_t)((1U << PB1) | (1U << PB2));

    ICR1  = PWM_TOP;
    OCR1A = 0;
    OCR1B = 0;

    /* Timer1 Mode 10: Phase Correct PWM, TOP = ICR1, non-inverting */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));
}

static void adc_init(void)
{
    ADMUX  = (uint8_t)(1U << REFS0);  /* AVCC (5 V), start on ADC0 */
    ADCSRB = 0;

    /* Prescaler = 32 (500 kHz -> 26 us per conversion) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADSC) | (1U << ADIE) |
                       (1U << ADPS2) | (1U << ADPS0));
}

int main(void)
{
    pwm_init();
    adc_init();
    sei();

    for (;;) {
        /* Cell monitoring and balancing run in ISR(ADC_vect) */
    }
}
