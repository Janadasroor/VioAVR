#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * RC Charge-Time Capacitive Touch Button Sensor
 * ATmega328P @ 16 MHz
 *
 * - PB0 (do8):  Charge/discharge drive pin through 100k resistor to touch pad
 * - PD2 (di26): Pad threshold comparator digital input (~2.5 V)
 * - PB1 (do9):  TOUCH_DETECT output (HIGH when charge time > threshold)
 *
 * Timing (16 MHz Timer1, prescaler 1 -> 62.5 ns/tick):
 *   Base  (1.0 nF):  t_half ~  69 us (~1109 ticks)
 *   Touch (2.5 nF):  t_half ~ 173 us (~2772 ticks)
 *   Threshold:       1800 ticks (~112.5 us)
 */

#define TOUCH_THRESH_TICKS  1800U
#define MAX_CHARGE_TICKS    8000U   /* 500 us timeout */

static void hw_init(void) {
    /* PB0 (drive) and PB1 (TOUCH_DETECT) as outputs */
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1));

    /* PD2 as digital input (no internal pull-up) */
    DDRD &= (uint8_t)~(1 << PD2);
    PORTD &= (uint8_t)~(1 << PD2);

    /* Timer1 normal mode, prescaler = 1 (16 MHz) */
    TCCR1A = 0;
    TCCR1B = (1 << CS10);
}

static uint16_t measure_charge_ticks(void) {
    /* Discharge pad thoroughly through 100k */
    PORTB &= (uint8_t)~(1 << PB0);
    _delay_us(650);

    /* Start charging and time rising edge to PD2 threshold */
    TCNT1 = 0;
    PORTB |= (1 << PB0);
    while (!(PIND & (1 << PD2))) {
        if (TCNT1 >= MAX_CHARGE_TICKS) {
            break;
        }
    }
    return TCNT1;
}

int main(void) {
    hw_init();

    while (1) {
        uint16_t ticks = measure_charge_ticks();
        if (ticks > TOUCH_THRESH_TICKS) {
            PORTB |= (1 << PB1);
        } else {
            PORTB &= (uint8_t)~(1 << PB1);
        }
    }

    return 0;
}
