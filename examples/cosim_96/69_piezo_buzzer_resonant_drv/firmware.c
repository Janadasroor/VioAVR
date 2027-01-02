#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * BTL H-Bridge Resonant Piezo Transducer Alarm Driver (4.0 kHz)
 * MCU: ATmega328P @ 16 MHz
 *
 * BTL output A : PB1 (OC1A / do9)  - non-inverting 50% square wave
 * BTL output B : PB2 (OC1B / do10) - inverting 180 deg anti-phase (10 Vpp BTL)
 *
 * Siren cadence:
 *   0..4 ms : 4.00 kHz resonant burst
 *   4..6 ms : silent (both terminals LOW)
 *   6..10 ms: 4.00 kHz resonant burst
 */

#define ICR1_4KHZ  2000U   /* 16 MHz / (2 * 2000) = 4000.0 Hz (Mode 8) */

static void btl_init(void)
{
    /* PB1 and PB2 as outputs, initially LOW */
    DDRB  |= (1U << DDB1) | (1U << DDB2);
    PORTB &= (uint8_t)~((1U << PORTB1) | (1U << PORTB2));

    /* Mode 8: Phase & Freq Correct PWM, TOP = ICR1, prescaler = 1 */
    ICR1   = ICR1_4KHZ;
    OCR1A  = ICR1_4KHZ / 2U;
    OCR1B  = ICR1_4KHZ / 2U;
    TCNT1  = 0U;
    TCCR1B = (1U << WGM13) | (1U << CS10);
}

static void btl_tone_on(void)
{
    /* Non-inverting OC1A, inverting OC1B -> exact 180 deg anti-phase BTL */
    TCCR1A = (1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0);
}

static void btl_tone_off(void)
{
    /* Disconnect OC1A/OC1B and clamp both piezo terminals LOW */
    TCCR1A = 0U;
    PORTB &= (uint8_t)~((1U << PORTB1) | (1U << PORTB2));
}

int main(void)
{
    btl_init();

    for (;;) {
        btl_tone_on();
        _delay_ms(4);

        btl_tone_off();
        _delay_ms(2);
    }

    return 0;
}
