/*
 * EV HV Battery Insulation Monitoring Device (IMD) Chassis-Leakage Detector
 * VioAVR + VioMATRIXC Co-Simulation Example 152 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 CTC Mode 4 (1.0 kHz -> 1.0 ms half-cycle) alternates active bridge
 *     injection switches:
 *       PB0 (do8, SW_POS): HV+ injection branch (200k to chassis)
 *       PB1 (do9, SW_NEG): HV- injection branch (200k to chassis)
 *   - Measures v_imd = |V(HV-)| / 100 on ADC0 (PC0, channel=16):
 *       Healthy (R_iso = 2M):  SW_NEG phase -> ~0.80 V (~164 counts)
 *       Fault   (R_iso = 50k): SW_NEG phase -> ~3.11 V (~638 counts)
 *   - When SW_NEG phase reading exceeds safety threshold (>= 410 counts / 2.0 V)
 *     for 2 consecutive cycles, asserts ISO_FAULT (PB2/do10 = HIGH) and opens
 *     HV_OK (PB3/do11 = LOW).
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define TICK_OCR      1999U  /* 16 MHz / (8 * (1999 + 1)) = 1.0 kHz (1.0 ms) */
#define FAULT_ADC_TH  410U   /* 2.00 V threshold during SW_NEG phase (~120k R_iso) */
#define FAULT_COUNT_N 2U     /* 2 consecutive fault cycles to latch ISO_FAULT */

static volatile uint8_t phase_tick = 0U;
static volatile uint8_t inj_phase  = 0U; /* 0 = SW_NEG active, 1 = SW_POS active */

ISR(TIMER1_COMPA_vect) {
    phase_tick = 1U;
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB0=SW_POS, PB1=SW_NEG, PB2=ISO_FAULT, PB3=HV_OK */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2) | (1U << PB3));
    /* Start healthy: HV_OK HIGH, ISO_FAULT LOW, SW_NEG active */
    PORTB = (uint8_t)((1U << PB1) | (1U << PB3));
    inj_phase = 0U;

    /* Timer1: CTC Mode 4 (TOP = OCR1A = 1999), prescaler = 8 -> 1.0 ms tick */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    OCR1A  = TICK_OCR;
    TCCR1B = (uint8_t)((1U << WGM12) | (1U << CS11));
    TIMSK1 = (uint8_t)(1U << OCIE1A);

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/conversion) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    uint8_t fault_latched = 0U;
    uint8_t fault_hits    = 0U;

    hw_init();
    sei();

    for (;;) {
        if (!phase_tick) {
            continue;
        }
        phase_tick = 0U;

        /* Sample at end of active injection phase before toggling */
        uint16_t v_adc = adc_read_ch0();

        if (inj_phase == 0U && !fault_latched) {
            if (v_adc >= FAULT_ADC_TH) {
                if (++fault_hits >= FAULT_COUNT_N) {
                    fault_latched = 1U;
                    PORTB |= (uint8_t)(1U << PB2);        /* Assert ISO_FAULT */
                    PORTB &= (uint8_t)~(1U << PB3);       /* Open HV_OK */
                }
            } else {
                fault_hits = 0U;
            }
        }

        /* Alternate SW_NEG / SW_POS injection switches */
        inj_phase ^= 1U;
        if (inj_phase == 0U) {
            PORTB = (uint8_t)((PORTB & (uint8_t)~(1U << PB0)) | (1U << PB1));
        } else {
            PORTB = (uint8_t)((PORTB & (uint8_t)~(1U << PB1)) | (1U << PB0));
        }
    }
}
