/*
 * Piezoelectric Vibration Energy Harvester with Parallel-SSHI Resonant Inversion
 * Target: ATmega328P @ 16 MHz
 *
 * - PD2 (INT0 / di26): Sync trigger toggled at every displacement extremum
 *                      (zero-crossings of 500 Hz I_piezo, every 1.0 ms)
 * - PB0 (do8):         SSHI switch gate drive emitting a half-resonant pulse
 *                      t_p = pi * sqrt(L_sshi * C_p) = pi * sqrt(500uH * 200nF) ~= 31 us
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/delay.h>
#include <stdint.h>

#define SSHI_PULSE_US 31U

ISR(INT0_vect)
{
    /* Fire half-resonant SSHI voltage-inversion pulse */
    PORTB |= (1U << PB0);
    _delay_us(SSHI_PULSE_US);
    PORTB &= (uint8_t)~(1U << PB0);
}

static void io_init(void)
{
    /* PB0 = SSHI switch control (LOW initially) */
    DDRB  |= (1U << PB0);
    PORTB &= (uint8_t)~(1U << PB0);

    /* PD2 (INT0) = extremum sync input */
    DDRD  &= (uint8_t)~(1U << PD2);
    PORTD &= (uint8_t)~(1U << PD2);

    /* Trigger INT0 on any logical change (both + and - displacement extrema) */
    EICRA = (1U << ISC00);
    EIMSK = (1U << INT0);
}

int main(void)
{
    io_init();
    sei();

    for (;;) {
        /* SSHI switching handled by INT0_vect ISR */
    }
}
