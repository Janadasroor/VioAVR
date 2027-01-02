#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Example 59: 40 kHz Ultrasonic Time-of-Flight (ToF) Rangefinder
 * MCU: ATmega328P @ 16 MHz
 *
 * Pin mapping:
 *   PB0 (do8)  : ECHO_VALID indicator output (active high after echo capture)
 *   PB1 (do9)  : 8-cycle 40 kHz ultrasonic TX burst output (200 us)
 *   PB2 (do10) : OC1B PWM DAC output proportional to measured distance (5 V/m)
 *   PD2 (di26) : INT0 echo comparator input (rising edge = echo arrival)
 */

static volatile uint8_t echo_captured = 0;
static volatile uint16_t echo_ticks = 0;

ISR(INT0_vect)
{
    if (!echo_captured) {
        echo_ticks = TCNT1;
        echo_captured = 1;
        /* Disable further INT0 triggers */
        EIMSK &= (uint8_t)~(1 << INT0);
    }
}

static void transmit_40khz_burst(uint8_t cycles)
{
    uint16_t next_edge = 25; /* 25 ticks @ 2 MHz = 12.5 us (half-period of 40 kHz) */

    TCNT1 = 0;
    for (uint8_t i = 0; i < cycles; i++) {
        PORTB |= (1 << PB1);
        while (TCNT1 < next_edge) {
        }
        next_edge += 25;

        PORTB &= (uint8_t)~(1 << PB1);
        while (TCNT1 < next_edge) {
        }
        next_edge += 25;
    }
}

static void start_distance_pwm_dac(uint8_t duty)
{
    /* Stop Timer1 and reconfigure for Fast PWM (mode 14, TOP=ICR1=255) on OC1B (PB2) */
    TCCR1A = 0;
    TCCR1B = 0;
    TCNT1 = 0;
    ICR1 = 255;
    OCR1B = duty;
    /* Non-inverting Fast PWM on OC1B (PB2), prescaler = 1 -> 16 MHz / 256 = 62.5 kHz */
    TCCR1A = (1 << COM1B1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

int main(void)
{
    /* Configure PB0 (ECHO_VALID), PB1 (TX), PB2 (OC1B distance DAC) as outputs */
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2);
    PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1) | (1 << PB2));

    /* Configure PD2 (INT0) as input */
    DDRD &= (uint8_t)~(1 << PD2);

    /* Timer1 normal mode, prescaler = 8 -> 2 MHz (0.5 us resolution) */
    TCCR1A = 0;
    TCCR1B = (1 << CS11);
    TCNT1 = 0;

    /* Small startup settle before TX burst (100 us = 200 ticks) */
    while (TCNT1 < 200) {
    }

    /* Transmit 8-cycle 40 kHz burst (200 us) starting at TCNT1 = 0 */
    transmit_40khz_burst(8);

    /* Blanking interval: wait until 600 us (1200 ticks) after burst start
     * to ignore transducer ring-down crosstalk on the receiver. */
    while (TCNT1 < 1200) {
    }

    /* Clear pending INT0 flag and enable rising-edge interrupt on PD2 */
    EICRA = (1 << ISC01) | (1 << ISC00);
    EIFR = (1 << INTF0);
    EIMSK = (1 << INT0);
    sei();

    /* Wait for echo arrival (timeout at ~7.5 ms = 15000 ticks) */
    while (!echo_captured && TCNT1 < 15000) {
    }

    if (echo_captured) {
        /* Convert Timer1 ticks (0.5 us/tick) to distance in mm:
         *   d_mm = (t_us * 343) / 2000 = (ticks * 343) / 4000
         * Map 0..1000 mm (0..1.00 m) to 0..255 PWM duty (5 V/m, so 0.50 m -> ~2.5 V). */
        uint32_t d_mm = ((uint32_t)echo_ticks * 343UL) / 4000UL;
        uint32_t duty_calc = (d_mm * 255UL) / 1000UL;
        if (duty_calc > 255UL) {
            duty_calc = 255UL;
        }

        /* Assert ECHO_VALID (PB0) and output distance voltage via OC1B PWM DAC (PB2) */
        PORTB |= (1 << PB0);
        start_distance_pwm_dac((uint8_t)duty_calc);
    }

    while (1) {
    }
}
