#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * CAN Bus Physical-Layer Wired-AND Arbitration & Contention Detector
 * Target: ATmega328P @ 16 MHz
 *
 * - PB0 (do8) : TX_DOM (1 = drive dominant bit 0 onto CAN bus, 0 = release recessive 1)
 * - PB1 (do9) : ARB_LOST (asserted immediately when sending recessive 1 but reading dominant 0)
 * - PD2 (di26): RX_BUS from differential CAN comparator (1 = recessive, 0 = dominant)
 *
 * Uses Timer1 (prescaler 8 -> 2 MHz, 0.5 us/tick) for exact 200 us bit timing
 * and mid-bit sampling at 100 us.
 */

#define BIT_TICKS       400U    /* 200 us @ 2 MHz */
#define SAMPLE_TICKS    200U    /* 100 us @ 2 MHz */

/* 11-bit sequence (MSB first): CAN logic (0 = dominant, 1 = recessive) */
/* Pattern: 0, 1, 0, 1, 0, 1, 1, 1, 0, 1, 0 -> bit 6 (1.2..1.4 ms) is recessive */
#define TX_PATTERN      0x2AEU  /* 010_1010_1110 -> LSB/MSB order below */
#define TX_LEN          11U

static void wait_until_ticks(uint16_t ticks) {
    while (TCNT1 < ticks) {
    }
}

int main(void) {
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= ~((1 << PB0) | (1 << PB1));
    DDRD &= ~(1 << PD2);

    /* Timer1 normal mode, prescaler 8 -> 0.5 us/tick */
    TCCR1A = 0;
    TCCR1B = (1 << CS11);

    /* Bit sequence: 0=dominant, 1=recessive (indices 0..10) */
    const uint8_t bits[TX_LEN] = { 0, 1, 0, 1, 0, 1, 1, 1, 0, 1, 0 };
    uint8_t arb_lost = 0;

    for (uint8_t i = 0; i < TX_LEN; i++) {
        TCNT1 = 0;

        if (!arb_lost && bits[i] == 0) {
            PORTB |= (1 << PB0);    /* TX_DOM = 1 (dominant) */
        } else {
            PORTB &= ~(1 << PB0);   /* TX_DOM = 0 (recessive / back off) */
        }

        wait_until_ticks(SAMPLE_TICKS);

        /* Sample differential receiver RX_BUS (PD2 / di26) */
        uint8_t rx_bus = (PIND & (1 << PD2)) ? 1U : 0U;
        if (!arb_lost && bits[i] == 1 && rx_bus == 0) {
            arb_lost = 1;
            PORTB &= ~(1 << PB0);   /* release bus immediately */
            PORTB |= (1 << PB1);    /* assert ARB_LOST */
        }

        wait_until_ticks(BIT_TICKS);
    }

    /* Idle recessive after frame / backoff */
    PORTB &= ~(1 << PB0);
    while (1) {
    }

    return 0;
}
