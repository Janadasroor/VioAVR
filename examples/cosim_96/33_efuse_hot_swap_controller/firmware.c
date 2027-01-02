/*
 * 12V Smart eFuse / Hot-Swap Controller with Inrush Slew & OCP Trip (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 33
 *
 * Outputs:
 *   - PB1 (OC1A, do9): Timer1 40 kHz PWM ramping 0 -> 100% for soft-start slew;
 *                      slammed LOW immediately on overcurrent trip.
 *   - PB0 (do8):       Latched FAULT indicator (HIGH after OCP trip).
 * Input:
 *   - ADC0 (PC0):      10x shunt sense amplifier (0.1 ohm shunt -> 1.0 V/A).
 *                      Trip threshold: 3.0 A -> 3.00 V -> 614 counts (@ AVcc = 5.0 V).
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP       200U    /* 16 MHz / (2 * 200) = 40 kHz phase-correct PWM */
#define OCP_LIMIT     614U    /* 3.0 A @ 1.0 V/A = 3.00 V = 614 ADC counts */
#define RAMP_STEP     2U      /* +2 counts per 25 us -> 0..200 in 2.50 ms */
#define BLANK_TICKS   110U    /* Blank OCP during soft-start (2.75 ms) */

static volatile uint16_t soft_duty  = 0U;
static volatile uint8_t  blank_cnt  = BLANK_TICKS;
static volatile uint8_t  fault_flag = 0U;

static inline void efuse_trip_off(void) {
    /* Disconnect OC1A and slam gate LOW immediately */
    TCCR1A &= (uint8_t)~((1U << COM1A1) | (1U << COM1A0));
    PORTB  &= (uint8_t)~(1U << PB1);
    OCR1A   = 0U;
    PORTB  |= (uint8_t)(1U << PB0); /* Latch FAULT indicator */
    fault_flag = 1U;
}

/* 40 kHz Timer1 BOTTOM overflow ISR: controlled soft-start slew */
ISR(TIMER1_OVF_vect) {
    if (fault_flag) {
        return;
    }
    if (blank_cnt > 0U) {
        blank_cnt--;
    }
    if (soft_duty < PWM_TOP) {
        uint16_t next = soft_duty + RAMP_STEP;
        if (next >= PWM_TOP) {
            next = PWM_TOP;
            /* Hold PB1 solidly HIGH (100% ON) after soft-start completes */
            TCCR1A &= (uint8_t)~((1U << COM1A1) | (1U << COM1A0));
            PORTB  |= (uint8_t)(1U << PB1);
        }
        soft_duty = next;
        OCR1A     = next;
    }
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB0 (FAULT latch), PB1 (OC1A gate drive) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1), prescaler = 1 -> 40 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));
    TIMSK1 = (uint8_t)(1U << TOIE1);

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    hw_init();
    sei();

    for (;;) {
        uint16_t i_adc = adc_read_ch0();

        if (!fault_flag && blank_cnt == 0U && i_adc >= OCP_LIMIT) {
            cli();
            efuse_trip_off();
            sei();
        }
    }
}
