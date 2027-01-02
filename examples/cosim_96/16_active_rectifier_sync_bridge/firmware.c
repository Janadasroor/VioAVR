/*
 * Active Synchronous Full-Bridge Rectifier with Zero-Cross Drive
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Inputs:
 *   PD2 (do/di26): Positive half-cycle comparator (V(vac_p, vac_n) > +0.3 V)
 *   PD3 (do/di27): Negative half-cycle comparator (V(vac_n, vac_p) > +0.3 V)
 *
 * Outputs:
 *   PB1 (do9):  Positive diagonal MOSFET pair (vac_p -> vdc, vac_n -> GND)
 *   PB2 (do10): Negative diagonal MOSFET pair (vac_n -> vdc, vac_p -> GND)
 *
 * Dead-time interlock prevents cross-conduction / shoot-through when
 * reversing polarity across zero crossings.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

#define POL_POS_bm    (1U << PD2)
#define POL_NEG_bm    (1U << PD3)
#define GATE_POS_bm   (1U << PB1)
#define GATE_NEG_bm   (1U << PB2)
#define DEADTIME_US   20

enum {
    STATE_OFF = 0,
    STATE_POS = 1,
    STATE_NEG = 2
};

static inline void gates_all_off(void)
{
    PORTB &= (uint8_t)~(GATE_POS_bm | GATE_NEG_bm);
}

int main(void)
{
    /* Configure PB1, PB2 as outputs, initially OFF */
    gates_all_off();
    DDRB |= (uint8_t)(GATE_POS_bm | GATE_NEG_bm);

    /* Configure PD2, PD3 as high-Z digital inputs */
    DDRD &= (uint8_t)~(POL_POS_bm | POL_NEG_bm);

    uint8_t state = STATE_OFF;

    for (;;) {
        uint8_t pins = PIND;
        uint8_t pos = (uint8_t)((pins & POL_POS_bm) != 0U);
        uint8_t neg = (uint8_t)((pins & POL_NEG_bm) != 0U);

        uint8_t target = STATE_OFF;
        if (pos && !neg) {
            target = STATE_POS;
        } else if (neg && !pos) {
            target = STATE_NEG;
        }

        if (target != state) {
            /* Always turn both diagonal pairs OFF before changing state */
            gates_all_off();
            state = STATE_OFF;

            if (target != STATE_OFF) {
                _delay_us(DEADTIME_US);

                /* Re-sample inputs after dead-time to confirm polarity */
                pins = PIND;
                pos = (uint8_t)((pins & POL_POS_bm) != 0U);
                neg = (uint8_t)((pins & POL_NEG_bm) != 0U);

                if (target == STATE_POS && pos && !neg) {
                    PORTB = (uint8_t)((PORTB & ~GATE_NEG_bm) | GATE_POS_bm);
                    state = STATE_POS;
                } else if (target == STATE_NEG && neg && !pos) {
                    PORTB = (uint8_t)((PORTB & ~GATE_POS_bm) | GATE_NEG_bm);
                    state = STATE_NEG;
                }
            }
        }
    }
}
