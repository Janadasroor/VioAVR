/*
 * 24V DC Three-Phase 6-Switch SVPWM / 3rd-Harmonic PWM Inverter (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 11
 *
 * Outputs (synchronized phase-correct 8-bit PWM @ 31.37 kHz, TOP = 255):
 *   - Phase U: PD6 (OC0A, Timer0)
 *   - Phase V: PB1 (OC1A, Timer1)
 *   - Phase W: PB3 (OC2A, Timer2)
 *
 * 100 Hz SVPWM (sin(x) + (1/6)*sin(3x), normalized by 2/sqrt(3), m = 0.90)
 * 96-entry LUT updated in Timer0 BOTTOM overflow ISR using exact 120-deg offsets.
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define LUT_SIZE    96U
#define OFFSET_120  32U
#define OFFSET_240  64U

/* Q8 phase accumulator modulo (96 * 256 = 24576).
 * f_PWM = 16e6 / (2 * 255) = 31372.55 Hz
 * f_out = (78 * 31372.55) / 24576 = 99.57 Hz (~100 Hz) */
#define PHASE_MOD   (LUT_SIZE * 256U)
#define PHASE_STEP  78U

static const uint8_t svpwm_lut[LUT_SIZE] = {
    128, 140, 153, 166, 177, 188, 199, 208, 216, 223, 229, 233,
    237, 239, 241, 242, 242, 242, 241, 241, 240, 239, 238, 238,
    238, 238, 238, 239, 240, 241, 241, 242, 242, 242, 241, 239,
    237, 233, 229, 223, 216, 208, 199, 188, 177, 166, 153, 140,
    128, 115, 102,  89,  78,  67,  56,  47,  39,  32,  26,  22,
     18,  16,  14,  13,  13,  13,  14,  14,  15,  16,  17,  17,
     17,  17,  17,  16,  15,  14,  14,  13,  13,  13,  14,  16,
     18,  22,  26,  32,  39,  47,  56,  67,  78,  89, 102, 115
};

static volatile uint16_t phase_acc = 0U;

ISR(TIMER0_OVF_vect) {
    uint16_t acc = phase_acc + PHASE_STEP;
    if (acc >= PHASE_MOD) {
        acc -= PHASE_MOD;
    }
    phase_acc = acc;

    uint8_t idx_u = (uint8_t)(acc >> 8);
    uint8_t idx_v = (uint8_t)(idx_u + OFFSET_120);
    if (idx_v >= LUT_SIZE) {
        idx_v -= LUT_SIZE;
    }
    uint8_t idx_w = (uint8_t)(idx_u + OFFSET_240);
    if (idx_w >= LUT_SIZE) {
        idx_w -= LUT_SIZE;
    }

    OCR0A = svpwm_lut[idx_u];
    OCR1A = svpwm_lut[idx_v];
    OCR2A = svpwm_lut[idx_w];
}

static void hw_init(void) {
    /* Configure PWM outputs: PD6 (OC0A), PB1 (OC1A), PB3 (OC2A) */
    DDRD |= (uint8_t)(1U << PD6);
    DDRB |= (uint8_t)((1U << PB1) | (1U << PB3));

    /* Hold all timer prescalers during synchronized startup */
    GTCCR = (uint8_t)((1U << TSM) | (1U << PSRASY) | (1U << PSRSYNC));

    /* Zero counters and preload 120-deg initial duty values */
    TCNT0 = 0U;
    TCNT1 = 0U;
    TCNT2 = 0U;
    OCR0A = svpwm_lut[0];
    OCR1A = svpwm_lut[OFFSET_120];
    OCR2A = svpwm_lut[OFFSET_240];

    /* Timer0: 8-bit phase-correct PWM (Mode 1), non-inverting OC0A, prescaler = 1 */
    TCCR0A = (uint8_t)((1U << COM0A1) | (1U << WGM00));
    TCCR0B = (uint8_t)(1U << CS00);

    /* Timer1: 8-bit phase-correct PWM (Mode 1), non-inverting OC1A, prescaler = 1 */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM10));
    TCCR1B = (uint8_t)(1U << CS10);

    /* Timer2: 8-bit phase-correct PWM (Mode 1), non-inverting OC2A, prescaler = 1 */
    TCCR2A = (uint8_t)((1U << COM2A1) | (1U << WGM20));
    TCCR2B = (uint8_t)(1U << CS20);

    /* Enable Timer0 overflow ISR for SVPWM table update */
    TIMSK0 = (uint8_t)(1U << TOIE0);

    /* Release prescalers simultaneously for phase-aligned carriers */
    GTCCR = 0U;
}

int main(void) {
    hw_init();
    sei();
    for (;;) {
    }
}
