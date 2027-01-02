/*
 * Example 19: 3-Phase BLDC Motor Six-Step Trapezoidal Commutation Drive
 * MCU: ATmega328P @ 16 MHz
 *
 * Hall Sensor Inputs (120 deg shifted, from rotor electrical angle theta_e):
 *   PD2 (di26) = H_A
 *   PD3 (di27) = H_B
 *   PD4 (di28) = H_C
 *
 * 3-Phase Inverter Gate Outputs (PORTB):
 *   PB0 (do8)  = UH   PB1 (do9)  = UL
 *   PB2 (do10) = VH   PB3 (do11) = VL
 *   PB4 (do12) = WH   PB5 (do13) = WL
 *
 * Six-Step Sector Table (Hall code = (H_C << 2) | (H_B << 1) | H_A):
 *   5 (101): A+ -> B-   (UH PWM, VL ON)
 *   1 (001): A+ -> C-   (UH PWM, WL ON)
 *   3 (011): B+ -> C-   (VH PWM, WL ON)
 *   2 (010): B+ -> A-   (VH PWM, UL ON)
 *   6 (110): C+ -> A-   (WH PWM, UL ON)
 *   4 (100): C+ -> B-   (WH PWM, VL ON)
 *
 * High-side PWM chopping via Timer0 (~7.8 kHz, 75% duty cycle)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define GATE_UH  (1u << PB0)
#define GATE_UL  (1u << PB1)
#define GATE_VH  (1u << PB2)
#define GATE_VL  (1u << PB3)
#define GATE_WH  (1u << PB4)
#define GATE_WL  (1u << PB5)

#define PWM_DUTY_COUNTS  192u   /* 192 / 256 = 75% duty cycle */

static void io_init(void)
{
    /* PB0..PB5 as outputs (all gates OFF initially) */
    DDRB = (uint8_t)(GATE_UH | GATE_UL | GATE_VH | GATE_VL | GATE_WH | GATE_WL);
    PORTB = 0x00u;

    /* PD2, PD3, PD4 as inputs for Hall sensors H_A, H_B, H_C */
    DDRD &= (uint8_t)~((1u << PD2) | (1u << PD3) | (1u << PD4));
    PORTD &= (uint8_t)~((1u << PD2) | (1u << PD3) | (1u << PD4));
}

static void timer0_pwm_init(void)
{
    /* Normal free-running mode, prescaler = 8 -> 16MHz / (8 * 256) = 7.8125 kHz */
    TCCR0A = 0x00u;
    TCCR0B = (1u << CS01);
    TCNT0 = 0x00u;
}

int main(void)
{
    io_init();
    timer0_pwm_init();

    for (;;) {
        uint8_t hall = (PIND >> 2) & 0x07u;
        uint8_t pwm_on = (TCNT0 < PWM_DUTY_COUNTS) ? 1u : 0u;
        uint8_t out = 0x00u;

        switch (hall) {
            case 5u: /* 101: A+ -> B- */
                out = (uint8_t)(GATE_VL | (pwm_on ? GATE_UH : 0u));
                break;
            case 1u: /* 001: A+ -> C- */
                out = (uint8_t)(GATE_WL | (pwm_on ? GATE_UH : 0u));
                break;
            case 3u: /* 011: B+ -> C- */
                out = (uint8_t)(GATE_WL | (pwm_on ? GATE_VH : 0u));
                break;
            case 2u: /* 010: B+ -> A- */
                out = (uint8_t)(GATE_UL | (pwm_on ? GATE_VH : 0u));
                break;
            case 6u: /* 110: C+ -> A- */
                out = (uint8_t)(GATE_UL | (pwm_on ? GATE_WH : 0u));
                break;
            case 4u: /* 100: C+ -> B- */
                out = (uint8_t)(GATE_VL | (pwm_on ? GATE_WH : 0u));
                break;
            default: /* Invalid Hall state (000 or 111): all switches OFF */
                out = 0x00u;
                break;
        }

        PORTB = out;
    }

    return 0;
}
