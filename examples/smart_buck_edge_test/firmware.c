/*
 * Smart Synchronous Buck Converter Controller (ATmega328P @ 16 MHz)
 * Real-World Edge-Case Co-Simulation Stress Test for VioAVR + VioMATRIXC
 *
 * Exercises simultaneously:
 *   1. Complementary Phase-Correct PWM (Timer1 OC1A/OC1B @ 40 kHz) with 500 ns dead-time
 *   2. 2-channel multiplexed ADC (ADC0 = Vout/2, ADC1 = I_L current sense @ 1.0 V/A)
 *   3. Closed-loop soft-start ramp (0 -> 5.0 V over ~2.1 ms)
 *   4. Fixed-point PI regulation with anti-windup across 2.5x load step & 42% line sag
 *   5. Asynchronous hardware INT0 (PD2) overcurrent trip ISR (< 50 us shutdown)
 *   6. Latched fault LED on PB0 (ICP1!) + automatic hiccup recovery & re-soft-start
 *      (verifies ICP1 is properly disconnected when ICR1 is TOP in WGM Mode 10)
 *   7. Control-loop heartbeat on PB3 + Timer1 40 kHz OVF probe on PB5
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP       200U   /* 16 MHz / (2 * 200) = 40 kHz phase-correct PWM */
#define DEADTIME      8U     /* 8 ticks = 500 ns dead-time per edge */
#define MAX_DUTY      150U   /* 75% max duty cycle */
#define MIN_DUTY      4U     /* 2.0% min active duty */
#define VREF_FINAL    512    /* 2.50 V at ADC0 => 5.00 V Vout (1/2 divider) */
#define OCP_SW_LIMIT  655U   /* ~3.2 A software backup OCP limit (1.0 V/A -> 3.2V) */
#define HICCUP_TICKS  60U    /* 60 * 25 us = 1.5 ms fault cooldown */

static volatile uint8_t  fault_latched = 0;
static volatile uint16_t hiccup_cnt    = 0;
static volatile uint16_t soft_target   = 0;
static volatile int32_t  pi_integ      = 0;
static volatile uint8_t  duty_cmd      = 0;

static inline void gates_off_immediate(void) {
    TCCR1A &= (uint8_t)~((1 << COM1A1) | (1 << COM1A0) | (1 << COM1B1) | (1 << COM1B0));
    PORTB  &= (uint8_t)~((1 << PB1) | (1 << PB2));
    OCR1A   = 0;
    OCR1B   = PWM_TOP;
}

static inline void gates_enable_complementary(uint8_t duty) {
    if (duty > MAX_DUTY) duty = MAX_DUTY;
    uint16_t ocr_b = (uint16_t)duty + DEADTIME;
    if (ocr_b > PWM_TOP) ocr_b = PWM_TOP;
    OCR1A = duty;
    OCR1B = ocr_b;
    TCCR1A = (uint8_t)((1 << COM1A1) | (1 << COM1B1) | (1 << COM1B0) | (1 << WGM11));
}

static inline void trip_fault(void) {
    gates_off_immediate();
    PORTB |= (1 << PB0);       /* Assert FAULT_LED (shared with ICP1!) */
    fault_latched = 1;
    hiccup_cnt    = HICCUP_TICKS;
    soft_target   = 0;
    pi_integ      = (int32_t)MIN_DUTY * 256L;
    duty_cmd      = 0;
}

/* Asynchronous Hardware Overcurrent Trip on PD2 (INT0 rising edge) */
ISR(INT0_vect) {
    trip_fault();
}

/* 40 kHz Timer1 BOTTOM overflow: soft-start ramp & fault hiccup timer */
ISR(TIMER1_OVF_vect) {
    PINB = (1 << PB5);         /* 40 kHz OVF probe (20 kHz square wave) */

    if (fault_latched) {
        if (hiccup_cnt > 0) {
            hiccup_cnt--;
        } else if (!(PIND & (1 << PD2))) {
            fault_latched = 0;
            PORTB &= (uint8_t)~(1 << PB0);
            soft_target = 0;
            pi_integ    = (int32_t)MIN_DUTY * 256L;
            duty_cmd    = MIN_DUTY;
            gates_enable_complementary(MIN_DUTY);
        }
        return;
    }

    /* Soft-start ramp: +6 counts every 25 us => 512 counts in ~2.1 ms */
    if (soft_target < VREF_FINAL) {
        uint16_t next = soft_target + 5U;
        soft_target = (next > VREF_FINAL) ? VREF_FINAL : next;
    }
}

static uint16_t adc_read_channel(uint8_t ch) {
    ADMUX = (uint8_t)((1 << REFS0) | (ch & 0x07U));
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    DDRB  = (uint8_t)((1 << PB0) | (1 << PB1) | (1 << PB2) | (1 << PB3) | (1 << PB5));
    PORTB = 0;

    DDRD  &= (uint8_t)~(1 << PD2);
    PORTD &= (uint8_t)~(1 << PD2);

    TCCR1A = 0;
    TCCR1B = 0;
    TCNT1  = 0;
    ICR1   = PWM_TOP;
    pi_integ = (int32_t)MIN_DUTY * 256L;
    gates_enable_complementary(MIN_DUTY);
    TCCR1B = (uint8_t)((1 << WGM13) | (1 << CS10));
    TIMSK1 = (1 << TOIE1);

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock) */
    ADMUX  = (1 << REFS0);
    ADCSRA = (uint8_t)((1 << ADEN) | (1 << ADPS2) | (1 << ADPS0));

    /* INT0: rising-edge trigger for hardware OCP trip */
    EICRA = (uint8_t)((1 << ISC01) | (1 << ISC00));
    EIFR  = (1 << INTF0);
    EIMSK = (1 << INT0);

    sei();
}

int main(void) {
    hw_init();

    while (1) {
        uint16_t adc_v = adc_read_channel(0);
        uint16_t adc_i = adc_read_channel(1);

        PINB = (1 << PB3);     /* Control-loop heartbeat */

        if (fault_latched) {
            continue;
        }

        if (adc_i >= OCP_SW_LIMIT) {
            cli();
            trip_fault();
            sei();
            continue;
        }

        cli();
        int16_t target   = (int16_t)soft_target;
        uint8_t is_fault = fault_latched;
        sei();
        if (is_fault) continue;

        int16_t err = target - (int16_t)adc_v;

        /* Well-damped fixed-point PI controller (Q8 integrator) */
        int32_t next_i = pi_integ + ((int32_t)err * 5L);
        int32_t i_max  = (int32_t)MAX_DUTY * 256L;
        int32_t i_min  = (int32_t)MIN_DUTY * 256L;
        if (next_i > i_max) next_i = i_max;
        if (next_i < i_min) next_i = i_min;
        pi_integ = next_i;

        int32_t u = (pi_integ >> 8) + ((int32_t)err >> 4);
        if (u < (int32_t)MIN_DUTY) u = (int32_t)MIN_DUTY;
        if (u > (int32_t)MAX_DUTY) u = (int32_t)MAX_DUTY;

        cli();
        if (!fault_latched) {
            uint8_t new_duty = (uint8_t)u;
            uint16_t ocr_b = (uint16_t)new_duty + DEADTIME;
            if (ocr_b > PWM_TOP) ocr_b = PWM_TOP;
            /* Safe non-overlapping update order: prevents shoot-through if TOP
             * latches OCR1A/OCR1B between the two 16-bit writes. */
            if (new_duty > duty_cmd) {
                OCR1B = ocr_b;
                OCR1A = new_duty;
            } else {
                OCR1A = new_duty;
                OCR1B = ocr_b;
            }
            duty_cmd = new_duty;
        }
        sei();
    }
}
