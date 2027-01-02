#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Bipolar Stepper Motor Dual-H-Bridge Sine/Cosine Microstepping Drive
 * ATmega328P @ 16 MHz, 16-microstep LUT @ 200 electrical Hz (5 ms/cycle)
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 639 -> 25.0 kHz)
 *   - PB1 (OC1A, do9):  Phase A current magnitude PWM
 *   - PB2 (OC1B, do10): Phase B current magnitude PWM
 *   - PB0 (do8):        Phase A direction (0 = +, 1 = -)
 *   - PB3 (do11):       Phase B direction (0 = +, 1 = -)
 * - Exact 200 Hz phase accumulator: 25000 / (200 * 16) = 125 / 16 overflows/step
 */

#define PWM_TOP       639U    /* 16 MHz / (639 + 1) = 25.0 kHz */

/* 16-entry signed sin/cos LUT scaled to 90% of PWM_TOP (576 counts) */
static const int16_t sin_lut[16] = {
       0,  220,  407,  532,
     576,  532,  407,  220,
       0, -220, -407, -532,
    -576, -532, -407, -220
};

static volatile uint8_t  step_idx = 0;
static volatile uint16_t step_acc = 0;

static void apply_step(uint8_t idx) {
    int16_t val_a = sin_lut[idx & 0x0FU];
    int16_t val_b = sin_lut[(idx + 4U) & 0x0FU];  /* +90 deg cosine */

    uint8_t port = PORTB;
    if (val_a < 0) {
        port |= (1 << PB0);
        OCR1A = (uint16_t)(-val_a);
    } else {
        port &= (uint8_t)~(1 << PB0);
        OCR1A = (uint16_t)val_a;
    }

    if (val_b < 0) {
        port |= (1 << PB3);
        OCR1B = (uint16_t)(-val_b);
    } else {
        port &= (uint8_t)~(1 << PB3);
        OCR1B = (uint16_t)val_b;
    }
    PORTB = port;
}

ISR(TIMER1_OVF_vect) {
    step_acc += 16U;
    if (step_acc >= 125U) {
        step_acc -= 125U;
        step_idx = (uint8_t)((step_idx + 1U) & 0x0FU);
        apply_step(step_idx);
    }
}

static void hw_init(void) {
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2) | (1 << PB3);
    PORTB &= (uint8_t)~((1 << PB0) | (1 << PB3));

    TCCR1A = 0;
    TCCR1B = 0;
    TCNT1  = 0;

    ICR1 = PWM_TOP;
    apply_step(0);

    /* Non-inverting Fast PWM on OC1A (PB1) & OC1B (PB2), Mode 14 */
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << WGM11);
    TCCR1B = (1 << WGM13)  | (1 << WGM12)  | (1 << CS10);
    TIMSK1 = (1 << TOIE1);
}

int main(void) {
    hw_init();
    sei();

    while (1) {
        /* All microstepping updates are ISR-driven at exact 200 Hz */
    }

    return 0;
}
