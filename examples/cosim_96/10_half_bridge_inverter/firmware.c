/*
 * ±15V Split-Rail Half-Bridge Sinusoidal Inverter (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 10
 *
 * Features:
 *   - Timer1 complementary phase-correct SPWM (Mode 10, TOP = ICR1 = 320 -> 25 kHz)
 *     on PB1 (OC1A, high-side) and PB2 (OC1B, low-side) with 625 ns dead-time
 *   - 250-sample sine lookup table stepped every 40 us -> 100.0 Hz fundamental
 *   - Symmetric dead-time centering (OCR1A center = 155, OCR1B = OCR1A + 10)
 *     to minimize DC offset on the split-rail output
 *   - Modulation index m_a = 135 / 160 = 0.844 (~12.7 V ideal peak on ±15 V rails)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <stdint.h>

#define PWM_TOP     320U    /* 16 MHz / (2 * 320) = 25 kHz phase-correct PWM */
#define DEADTIME    10U     /* 10 ticks = 625 ns dead-time per switching edge */
#define LUT_SIZE    250U    /* 25 kHz / 250 = 100.0 Hz output sine wave */

/*
 * 250-entry sine table centered at (PWM_TOP - DEADTIME) / 2 = 155
 * with amplitude 135 (range 20..290; OCR1B = OCR1A + 10 -> 30..300).
 */
static const uint16_t sin_lut[LUT_SIZE] PROGMEM = {
    155U, 158U, 162U, 165U, 169U, 172U, 175U, 179U, 182U, 185U,
    189U, 192U, 195U, 198U, 202U, 205U, 208U, 211U, 214U, 217U,
    220U, 223U, 226U, 229U, 232U, 234U, 237U, 240U, 242U, 245U,
    247U, 250U, 252U, 255U, 257U, 259U, 261U, 263U, 265U, 267U,
    269U, 271U, 272U, 274U, 276U, 277U, 279U, 280U, 281U, 282U,
    283U, 284U, 285U, 286U, 287U, 288U, 288U, 289U, 289U, 289U,
    290U, 290U, 290U, 290U, 290U, 290U, 289U, 289U, 289U, 288U,
    288U, 287U, 286U, 285U, 284U, 283U, 282U, 281U, 280U, 279U,
    277U, 276U, 274U, 272U, 271U, 269U, 267U, 265U, 263U, 261U,
    259U, 257U, 255U, 252U, 250U, 247U, 245U, 242U, 240U, 237U,
    234U, 232U, 229U, 226U, 223U, 220U, 217U, 214U, 211U, 208U,
    205U, 202U, 198U, 195U, 192U, 189U, 185U, 182U, 179U, 175U,
    172U, 169U, 165U, 162U, 158U, 155U, 152U, 148U, 145U, 141U,
    138U, 135U, 131U, 128U, 125U, 121U, 118U, 115U, 112U, 108U,
    105U, 102U,  99U,  96U,  93U,  90U,  87U,  84U,  81U,  78U,
     76U,  73U,  70U,  68U,  65U,  63U,  60U,  58U,  55U,  53U,
     51U,  49U,  47U,  45U,  43U,  41U,  39U,  38U,  36U,  34U,
     33U,  31U,  30U,  29U,  28U,  27U,  26U,  25U,  24U,  23U,
     22U,  22U,  21U,  21U,  21U,  20U,  20U,  20U,  20U,  20U,
     20U,  21U,  21U,  21U,  22U,  22U,  23U,  24U,  25U,  26U,
     27U,  28U,  29U,  30U,  31U,  33U,  34U,  36U,  38U,  39U,
     41U,  43U,  45U,  47U,  49U,  51U,  53U,  55U,  58U,  60U,
     63U,  65U,  68U,  70U,  73U,  76U,  78U,  81U,  84U,  87U,
     90U,  93U,  96U,  99U, 102U, 105U, 108U, 112U, 115U, 118U,
    121U, 125U, 128U, 131U, 135U, 138U, 141U, 145U, 148U, 152U,
};

static volatile uint8_t  phase_idx = 0U;
static volatile uint16_t prev_ocr  = 155U;

/* 25 kHz Timer1 BOTTOM overflow ISR: advance sine phase and update duty */
ISR(TIMER1_OVF_vect) {
    uint8_t idx = phase_idx;
    uint16_t ocr_a = pgm_read_word(&sin_lut[idx]);
    uint16_t ocr_b = ocr_a + DEADTIME;

    /* Safe non-overlapping update order prevents shoot-through across writes */
    if (ocr_a > prev_ocr) {
        OCR1B = ocr_b;
        OCR1A = ocr_a;
    } else {
        OCR1A = ocr_a;
        OCR1B = ocr_b;
    }
    prev_ocr = ocr_a;

    idx++;
    if (idx >= LUT_SIZE) {
        idx = 0U;
    }
    phase_idx = idx;
}

static void pwm_init(void) {
    /* PB1 (OC1A, high-side) and PB2 (OC1B, low-side) as outputs */
    DDRB  = (uint8_t)((1U << PB1) | (1U << PB2));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1), prescaler = 1 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 155U;
    OCR1B  = 155U + DEADTIME;
    prev_ocr = 155U;

    /* Non-inverting OC1A (high-side), inverting OC1B (low-side) */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));
    TIMSK1 = (uint8_t)(1U << TOIE1);
}

int main(void) {
    pwm_init();
    sei();

    for (;;) {
        /* SPWM waveform generation runs autonomously in Timer1 OVF ISR */
    }
}
