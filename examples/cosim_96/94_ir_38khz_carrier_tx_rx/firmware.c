#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * 38 kHz Infrared Remote Control Carrier Modulator (NEC Burst) & RX Decoder
 *
 * Carrier:
 *   Timer1 Fast PWM Mode 14 (TOP = ICR1 = 420 -> 38.005 kHz @ 16 MHz)
 *   OCR1A = 140 (~33% duty cycle) on PB1 (OC1A, do9)
 *
 * NEC-style burst pattern (20 us Timer0 tick):
 *   0.00 .. 1.50 ms (ticks   0.. 74): AGC header burst (ON)
 *   1.50 .. 2.30 ms (ticks  75..114): Space (OFF)
 *   2.30 .. 2.86 ms (ticks 115..142): Bit 1 burst (ON)
 *   2.86 .. 3.42 ms (ticks 143..170): Space (OFF)
 *   3.42 .. 3.98 ms (ticks 171..198): Bit 2 burst (ON)
 *   3.98 .. 6.00 ms (ticks 199..   ): Idle (OFF)
 *
 * Receiver echo:
 *   PD2 (di26): active-low baseband envelope from TSOP-style RX front-end
 *   PB0 (do8):  decoded valid pulse flag (HIGH when PD2 is LOW)
 */

#define CARRIER_TOP     420U
#define CARRIER_DUTY    140U    /* ~33% duty cycle */

static inline void carrier_on(void)
{
    TCCR1A |= (1U << COM1A1);
}

static inline void carrier_off(void)
{
    TCCR1A &= ~(1U << COM1A1);
    PORTB &= ~(1U << PB1);
}

static void timer1_carrier_init(void)
{
    ICR1 = CARRIER_TOP;
    OCR1A = CARRIER_DUTY;
    TCNT1 = 0U;
    TCCR1A = (1U << WGM11);
    TCCR1B = (1U << WGM13) | (1U << WGM12) | (1U << CS10);
}

static void timer0_init_20us(void)
{
    TCCR0A = (1U << WGM01);
    OCR0A = 39U;            /* (16 MHz / 8) / 40 = 50 kHz (20 us) */
    TCNT0 = 0U;
    TIFR0 = (1U << OCF0A);
    TCCR0B = (1U << CS01);  /* prescaler = 8 */
}

int main(void)
{
    DDRB |= (1U << PB0) | (1U << PB1);
    PORTB &= ~((1U << PB0) | (1U << PB1));
    DDRD &= ~(1U << PD2);

    timer1_carrier_init();
    timer0_init_20us();

    uint16_t ticks = 0U;
    carrier_on();   /* Start AGC header burst at t=0 */

    for (;;) {
        /* Continuously echo active-low TSOP output (PD2) to PB0 (valid flag) */
        if ((PIND & (1U << PD2)) == 0U) {
            PORTB |= (1U << PB0);
        } else {
            PORTB &= ~(1U << PB0);
        }

        if (TIFR0 & (1U << OCF0A)) {
            TIFR0 = (1U << OCF0A);
            ticks++;

            if (ticks == 75U) {
                carrier_off();      /* 1.50 ms -> space */
            } else if (ticks == 115U) {
                carrier_on();       /* 2.30 ms -> bit 1 burst */
            } else if (ticks == 143U) {
                carrier_off();      /* 2.86 ms -> space */
            } else if (ticks == 171U) {
                carrier_on();       /* 3.42 ms -> bit 2 burst */
            } else if (ticks == 199U) {
                carrier_off();      /* 3.98 ms -> idle */
            }
        }
    }
}
