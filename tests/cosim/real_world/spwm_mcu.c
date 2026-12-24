#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/* Stage 2: Real ATmega328P Bipolar SPWM Controller with Hardware Dead-Time
 *
 * Timer1 Phase-Correct PWM (Mode 8, TOP = ICR1 = 400, prescaler = 1):
 *   f_carrier = 16 MHz / (2 * 400) = 20 kHz (50 us period)
 *   f_fund    = 20 kHz / 40        = 500 Hz (2 ms period)
 *   m_a       = 0.8 -> amplitude = 160 around center 200
 *   dead-time = 20 ticks = 1.25 us (OCR1A = d - DT, OCR1B = d + DT)
 *
 * Outputs (bipolar complementary):
 *   PB1 (OC1A, do9):  Leg A HIGH / Leg B LOW  (non-inverting, compare = d - DT)
 *   PB2 (OC1B, do10): Leg A LOW  / Leg B HIGH (inverting,     compare = d + DT)
 */
#define PWM_TOP 400
#define DT_TICKS 20
#define TABLE_LEN 40

static const uint16_t kSineTable[TABLE_LEN] = {
    200, 225, 249, 273, 294, 313, 329, 343, 352, 358,
    360, 358, 352, 343, 329, 313, 294, 273, 249, 225,
    200, 175, 151, 127, 106,  87,  71,  57,  48,  42,
     40,  42,  48,  57,  71,  87, 106, 127, 151, 175
};

static volatile uint8_t g_idx = 0;

static inline void apply_duty(uint16_t d) {
    uint16_t a = (d > DT_TICKS) ? (d - DT_TICKS) : 0;
    uint16_t b = (d + DT_TICKS < PWM_TOP) ? (d + DT_TICKS) : PWM_TOP;
    OCR1A = a;
    OCR1B = b;
}

ISR(TIMER1_OVF_vect) {
    uint8_t idx = g_idx + 1;
    if (idx >= TABLE_LEN) idx = 0;
    g_idx = idx;
    apply_duty(kSineTable[idx]);
}

int main(void) {
    DDRB |= (1 << PB1) | (1 << PB2);

    ICR1 = PWM_TOP;
    apply_duty(kSineTable[0]);

    /* Mode 8: Phase & Frequency Correct PWM, TOP = ICR1.
     * OC1A non-inverting (COM1A1), OC1B inverting (COM1B1 | COM1B0). */
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << COM1B0);
    TCCR1B = (1 << WGM13) | (1 << CS10);
    TIMSK1 = (1 << TOIE1);

    sei();
    while (1) {
    }
}
