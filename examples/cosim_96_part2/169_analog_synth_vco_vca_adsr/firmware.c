/*
 * Example 169: Analog Synthesizer ADSR Envelope Generator (VCO/VCA Voice)
 * MCU: ATmega328P @ 16 MHz
 *
 * Input:
 *   PD2 (di26): NOTE_GATE (HIGH from 2 ms .. 12 ms)
 *
 * Outputs:
 *   PB1 (OC1A, do9): Timer1 Fast PWM Mode 14, TOP = ICR1 = 255 (62.5 kHz) -> v_env
 *   PB0 (do8):       ENV_ACTIVE indicator (HIGH while envelope > 0)
 *
 * ADSR timing (synchronized to 16 us Timer1 overflow ticks):
 *   - Attack:  2 ms (125 ticks, 0 -> 255)
 *   - Decay:   2 ms (125 ticks, 255 -> 153 = 60% Sustain)
 *   - Sustain: 60% (3.00 V filtered) held while NOTE_GATE is HIGH
 *   - Release: 4 ms (250 ticks, 153 -> 0)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         255u    /* 16 MHz / 256 = 62.5 kHz (16 us tick) */

/* Q8 fixed-point envelope levels (0 .. 255*256) */
#define ENV_MAX_Q8      ((int32_t)255 * 256L)
#define ENV_SUS_Q8      ((int32_t)153 * 256L)   /* 60% sustain -> 3.00 V */

/* Per-tick increments (16 us/tick):
 *   Attack:  65280 / 125 = 522
 *   Decay:   (65280 - 39168) / 125 = 209
 *   Release: 39168 / 250 = 157 */
#define ATTACK_STEP_Q8  522L
#define DECAY_STEP_Q8   209L
#define RELEASE_STEP_Q8 157L

typedef enum {
    ADSR_IDLE = 0,
    ADSR_ATTACK,
    ADSR_DECAY,
    ADSR_SUSTAIN,
    ADSR_RELEASE
} adsr_state_t;

static void timer1_env_init(void)
{
    DDRB |= (1 << PB1) | (1 << PB0);
    DDRD &= ~(1 << PD2);
    PORTB &= ~(1 << PB0);

    ICR1 = PWM_TOP;
    OCR1A = 0;
    TCNT1 = 0;

    /* Fast PWM Mode 14 (TOP = ICR1), non-inverting OC1A, prescaler = 1 */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
    TIFR1 = (1 << TOV1);
}

int main(void)
{
    adsr_state_t state = ADSR_IDLE;
    int32_t env_q8 = 0;
    uint8_t prev_gate = 0;

    timer1_env_init();

    for (;;) {
        /* Wait for 16 us Timer1 overflow */
        while (!(TIFR1 & (1 << TOV1))) {
            /* wait */
        }
        TIFR1 = (1 << TOV1);

        uint8_t gate = (PIND & (1 << PD2)) ? 1u : 0u;

        /* Gate edge detection */
        if (gate && !prev_gate) {
            state = ADSR_ATTACK;
        } else if (!gate && prev_gate) {
            state = ADSR_RELEASE;
        }
        prev_gate = gate;

        switch (state) {
        case ADSR_IDLE:
            env_q8 = 0;
            break;

        case ADSR_ATTACK:
            env_q8 += ATTACK_STEP_Q8;
            if (env_q8 >= ENV_MAX_Q8) {
                env_q8 = ENV_MAX_Q8;
                state = ADSR_DECAY;
            }
            break;

        case ADSR_DECAY:
            env_q8 -= DECAY_STEP_Q8;
            if (env_q8 <= ENV_SUS_Q8) {
                env_q8 = ENV_SUS_Q8;
                state = ADSR_SUSTAIN;
            }
            break;

        case ADSR_SUSTAIN:
            env_q8 = ENV_SUS_Q8;
            break;

        case ADSR_RELEASE:
            env_q8 -= RELEASE_STEP_Q8;
            if (env_q8 <= 0) {
                env_q8 = 0;
                state = ADSR_IDLE;
            }
            break;
        }

        uint16_t pwm = (uint16_t)(env_q8 >> 8);
        if (pwm > PWM_TOP) {
            pwm = PWM_TOP;
        }
        OCR1A = pwm;

        if (pwm > 0) {
            PORTB |= (1 << PB0);
        } else {
            PORTB &= ~(1 << PB0);
        }
    }

    return 0;
}
