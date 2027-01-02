/*
 * Window Voltage Supervisor with Hysteresis Brownout & Reset Holdoff
 * Target: ATmega328P @ 16 MHz
 *
 * - Monitored 3.3V rail sampled directly on ADC0 (PC0, channel=16, AVCC=5.0V)
 * - Window thresholds:
 *     UVLO trip    < 2.95V (ADC < 604)
 *     UVLO release > 3.10V (ADC > 634) [hysteresis]
 *     OVLO trip    > 3.65V (ADC > 747)
 *     OVLO release < 3.55V (ADC < 726) [hysteresis]
 * - Active-low nRESET on PB0 (do8) with 1.5 ms release holdoff timer (Timer0 CTC)
 * - Fault-type indicator on PB1 (do9): HIGH while UVLO/OVLO fault is active
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define ADC_UVLO_TRIP   604U     /* 2.95V / 5.0V * 1023 */
#define ADC_UVLO_REL    634U     /* 3.10V / 5.0V * 1023 */
#define ADC_OVLO_TRIP   747U     /* 3.65V / 5.0V * 1023 */
#define ADC_OVLO_REL    726U     /* 3.55V / 5.0V * 1023 */

#define HOLDOFF_TICKS   15U      /* 15 * 100 us = 1.5 ms */

typedef enum {
    SUP_HOLDOFF = 0,
    SUP_OK,
    SUP_UV_FAULT,
    SUP_OV_FAULT
} sup_state_t;

static volatile sup_state_t sup_state   = SUP_UV_FAULT;
static volatile uint8_t     holdoff_cnt = 0U;

static void supervisor_update(uint16_t adc_val)
{
    sup_state_t st = sup_state;

    if (st == SUP_OK) {
        if (adc_val < ADC_UVLO_TRIP) {
            st = SUP_UV_FAULT;
            holdoff_cnt = 0U;
            PORTB = (uint8_t)((PORTB & ~(1U << PB0)) | (1U << PB1));
        } else if (adc_val > ADC_OVLO_TRIP) {
            st = SUP_OV_FAULT;
            holdoff_cnt = 0U;
            PORTB = (uint8_t)((PORTB & ~(1U << PB0)) | (1U << PB1));
        }
    } else if (st == SUP_UV_FAULT) {
        if (adc_val > ADC_UVLO_REL) {
            st = SUP_HOLDOFF;
            holdoff_cnt = 0U;
            PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1));
        } else {
            PORTB = (uint8_t)((PORTB & ~(1U << PB0)) | (1U << PB1));
        }
    } else if (st == SUP_OV_FAULT) {
        if (adc_val < ADC_OVLO_REL) {
            st = SUP_HOLDOFF;
            holdoff_cnt = 0U;
            PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1));
        } else {
            PORTB = (uint8_t)((PORTB & ~(1U << PB0)) | (1U << PB1));
        }
    } else { /* SUP_HOLDOFF */
        if (adc_val < ADC_UVLO_TRIP) {
            st = SUP_UV_FAULT;
            holdoff_cnt = 0U;
            PORTB = (uint8_t)((PORTB & ~(1U << PB0)) | (1U << PB1));
        } else if (adc_val > ADC_OVLO_TRIP) {
            st = SUP_OV_FAULT;
            holdoff_cnt = 0U;
            PORTB = (uint8_t)((PORTB & ~(1U << PB0)) | (1U << PB1));
        }
    }

    sup_state = st;
}

ISR(TIMER0_COMPA_vect)
{
    if (sup_state == SUP_HOLDOFF) {
        uint8_t cnt = (uint8_t)(holdoff_cnt + 1U);
        if (cnt >= HOLDOFF_TICKS) {
            sup_state = SUP_OK;
            holdoff_cnt = 0U;
            PORTB = (uint8_t)((PORTB | (1U << PB0)) & ~(1U << PB1));
        } else {
            holdoff_cnt = cnt;
        }
    }
}

ISR(ADC_vect)
{
    supervisor_update(ADC);
    ADCSRA |= (1U << ADSC);
}

static void io_init(void)
{
    /* PB0 = nRESET (active-low, start asserted LOW), PB1 = FAULT indicator */
    DDRB |= (1U << PB0) | (1U << PB1);
    PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1));
}

static void timer0_init(void)
{
    /* CTC Mode 2, prescaler = 8 (2 MHz), OCR0A = 199 -> 100 us tick */
    TCCR0A = (1U << WGM01);
    TCCR0B = (1U << CS01);
    OCR0A  = 199U;
    TIMSK0 = (1U << OCIE0A);
}

static void adc_init(void)
{
    /* AVCC ref (5.0V), ADC0 (PC0) */
    ADMUX  = (1U << REFS0);
    DIDR0  = (1U << ADC0D);
    /* Prescaler = 64 (250 kHz -> ~52 us/sample) */
    ADCSRA = (1U << ADEN) | (1U << ADIE) | (1U << ADPS2) | (1U << ADPS1);
    ADCSRA |= (1U << ADSC);
}

int main(void)
{
    io_init();
    timer0_init();
    adc_init();
    sei();

    for (;;) {
        /* All supervision runs in ADC_vect and TIMER0_COMPA_vect */
    }
}
