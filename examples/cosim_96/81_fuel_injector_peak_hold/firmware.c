/*
 * Automotive Low-Impedance Fuel Injector Peak-and-Hold Driver (ATmega328P @ 16 MHz)
 * VioAVR + VioMATRIXC Co-Simulation Example 81
 *
 * Inputs:
 *   - PD2 (di26): Injection trigger pulse (HIGH = active 1..7 ms)
 *   - ADC0 (PC0): 0.25 ohm sense shunt (1.00 V @ 4.0 A, 0.25 V @ 1.0 A)
 * Outputs:
 *   - PB1 (do9):  Low-side injector MOSFET gate drive
 *   - PB0 (do8):  Hold-mode status indicator (HIGH while in 1 A hold)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PEAK_LIMIT_CNT   195U   /* 3.80 A @ 0.25 ohm = 0.95 V = 195 ADC counts */
#define HOLD_HIGH_CNT    54U    /* 1.05 A upper hysteresis threshold */
#define HOLD_LOW_CNT     48U    /* 0.94 A lower hysteresis threshold */

#define STATE_IDLE       0U
#define STATE_PEAK       1U
#define STATE_HOLD       2U

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0); /* AVcc reference, ADC0 (PC0) */
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB0 (HOLD indicator), PB1 (injector gate drive) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* PD2 (trigger input) as high-Z input */
    DDRD  &= (uint8_t)~(1U << PD2);
    PORTD &= (uint8_t)~(1U << PD2);

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    uint8_t state = STATE_IDLE;
    hw_init();

    for (;;) {
        uint8_t  trig  = (PIND & (uint8_t)(1U << PD2)) ? 1U : 0U;
        uint16_t i_adc = adc_read_ch0();

        if (!trig) {
            state = STATE_IDLE;
            PORTB &= (uint8_t)~((1U << PB1) | (1U << PB0));
            continue;
        }

        if (state == STATE_IDLE) {
            state = STATE_PEAK;
            PORTB |= (uint8_t)(1U << PB1);  /* Turn ON 100% for fast peak opening */
            PORTB &= (uint8_t)~(1U << PB0);
        } else if (state == STATE_PEAK) {
            if (i_adc >= PEAK_LIMIT_CNT) {
                state = STATE_HOLD;
                PORTB &= (uint8_t)~(1U << PB1); /* End peak phase */
                PORTB |= (uint8_t)(1U << PB0);  /* Enter HOLD phase */
            }
        } else {
            /* STATE_HOLD: hysteretic current regulation around 1.0 A */
            if (i_adc >= HOLD_HIGH_CNT) {
                PORTB &= (uint8_t)~(1U << PB1);
            } else if (i_adc <= HOLD_LOW_CNT) {
                PORTB |= (uint8_t)(1U << PB1);
            }
        }
    }
}
