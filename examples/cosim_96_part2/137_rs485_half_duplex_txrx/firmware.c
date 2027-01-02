/*
 * Example 137: RS-485 Half-Duplex Differential Bus Transceiver
 *              (120-Ohm Terminated Line + Direction Enable)
 * MCU: ATmega328P @ 16 MHz
 *
 * Pins:
 *   PB0 (do8):  DE      (Driver Enable, active HIGH)
 *   PB1 (do9):  TXD     (Bit-banged 10 kbps UART, idle HIGH)
 *   PB2 (do10): TX_DONE (HIGH after frame TX, DE release, and idle bias check)
 *   PD2 (di26): RX_OUT  (Differential receiver output, HIGH when Va-Vb > 0.1 V)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

#define BIT_TIME_US   100u    /* 10 kbps UART */
#define FRAME_BYTE    0xA5u   /* 0b10100101 alternating test pattern */

static void uart_tx_byte(uint8_t data)
{
    /* Start bit (LOW) */
    PORTB &= ~(1 << PB1);
    _delay_us(BIT_TIME_US);

    /* 8 data bits, LSB first */
    for (uint8_t i = 0; i < 8u; i++) {
        if (data & (1u << i)) {
            PORTB |= (1 << PB1);
        } else {
            PORTB &= ~(1 << PB1);
        }
        _delay_us(BIT_TIME_US);
    }

    /* Stop bit (HIGH) */
    PORTB |= (1 << PB1);
    _delay_us(BIT_TIME_US);
}

int main(void)
{
    /* PB0 (DE), PB1 (TXD), PB2 (TX_DONE) as outputs; PD2 (RX_OUT) as input */
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2);
    DDRD &= ~(1 << PD2);

    /* Idle state: DE = 0 (Hi-Z / receive), TXD = 1 (mark), TX_DONE = 0 */
    PORTB = (1 << PB1);

    /* Pre-transmit idle bus window (0..300 us) */
    _delay_us(300);

    /* Assert DE (enable RS-485 differential driver) */
    PORTB |= (1 << PB0);
    _delay_us(100);

    /* Transmit 0xA5 twice at 10 kbps (0.4 ms .. 2.4 ms) */
    uart_tx_byte(FRAME_BYTE);
    uart_tx_byte(FRAME_BYTE);

    /* Hold stop bit and release DE back to receive / idle mode (~2.5 ms) */
    _delay_us(100);
    PORTB &= ~(1 << PB0);

    /* Wait for bus to settle to fail-safe bias voltage (+0.48 V) */
    _delay_us(200);

    /* Verify differential receiver sees idle fail-safe mark (HIGH) on PD2 */
    if (PIND & (1 << PD2)) {
        PORTB |= (1 << PB2); /* Assert TX_DONE */
    }

    for (;;) {
        /* Idle receive state */
    }

    return 0;
}
