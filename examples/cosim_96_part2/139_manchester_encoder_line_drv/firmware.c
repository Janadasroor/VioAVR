#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Pin assignments:
 *   PB0 (do8)  -> MAN_TX  (5 kbps IEEE 802.3 Manchester line output, 100 us half-bit)
 *   PB1 (do9)  -> SYNC_OK (asserted high when mid-bit transitions verified on MAN_RX)
 *   PD2 (di26) -> MAN_RX  (Schmitt-triggered AC-coupled channel return)
 */
#define MAN_TX_BIT      (1U << PB0)
#define SYNC_OK_BIT     (1U << PB1)
#define MAN_RX_BIT      (1U << PD2)

#define TX_PATTERN      0xB3U   /* 1011_0011 MSB-first */
#define SYNC_LOCK_REQ   6U      /* Consecutive valid mid-bit transitions */

/* Timer1 CTC half-bit period: prescaler 8 (0.5 us/tick) * 200 = 100 us */
#define HALF_BIT_OCR    199U

static void timer1_init_100us(void) {
    TCCR1A = 0U;
    TCNT1 = 0U;
    OCR1A = HALF_BIT_OCR;
    TCCR1B = (uint8_t)((1U << WGM12) | (1U << CS11));
    TIFR1 = (uint8_t)(1U << OCF1A);
}

int main(void) {
    uint8_t bit_idx = 0U;
    uint8_t half = 0U;
    uint8_t prev_rx = 0U;
    uint8_t sync_cnt = 0U;

    DDRB |= (uint8_t)(MAN_TX_BIT | SYNC_OK_BIT);
    DDRD &= (uint8_t)~MAN_RX_BIT;
    PORTB = 0U;

    timer1_init_100us();

    while (1) {
        /* Current data bit, MSB first */
        uint8_t data_bit = (uint8_t)((TX_PATTERN >> (7U - bit_idx)) & 0x01U);

        /* IEEE 802.3 Manchester: '1' = 0->1, '0' = 1->0 */
        uint8_t tx_level = (half == 0U) ? (uint8_t)(data_bit ^ 1U) : data_bit;
        if (tx_level) {
            PORTB |= MAN_TX_BIT;
        } else {
            PORTB &= (uint8_t)~MAN_TX_BIT;
        }

        /* Wait for 100 us half-bit tick */
        while ((TIFR1 & (uint8_t)(1U << OCF1A)) == 0U) {
            /* Busy-wait for deterministic 5 kbps timing */
        }
        TIFR1 = (uint8_t)(1U << OCF1A);

        /* Sample AC-coupled receiver on PD2 (di26) */
        uint8_t curr_rx = (uint8_t)((PIND & MAN_RX_BIT) ? 1U : 0U);
        if (half == 1U) {
            /* Every valid Manchester bit must transition at mid-bit */
            if (curr_rx != prev_rx) {
                if (sync_cnt < SYNC_LOCK_REQ) {
                    sync_cnt++;
                } else {
                    PORTB |= SYNC_OK_BIT;
                }
            } else {
                sync_cnt = 0U;
                PORTB &= (uint8_t)~SYNC_OK_BIT;
            }
        }
        prev_rx = curr_rx;

        /* Advance half-bit and bit index */
        if (half == 0U) {
            half = 1U;
        } else {
            half = 0U;
            bit_idx = (uint8_t)((bit_idx + 1U) & 0x07U);
        }
    }

    return 0;
}
