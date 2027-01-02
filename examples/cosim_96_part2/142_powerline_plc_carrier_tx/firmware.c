#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * Power-Line Communication (PLC) 50 kHz Carrier Coupler Over 50 Hz AC Mains
 * ATmega328P @ 16 MHz
 *
 * - PB1 (OC1A, do9) : 50 kHz burst-modulated PLC carrier (Timer1 CTC toggle)
 * - PB0 (do8)       : PLC_RX_VALID carrier detect output
 * - ADC0 (PC0, channel=16) : Receiver envelope detector output (v_plc_rx)
 *
 * Burst schedule (~100 us/tick loop):
 *   0..5 ms   : Carrier OFF
 *   5..15 ms  : 50 kHz PLC carrier burst ON
 *   15..20 ms : Carrier OFF
 */

#define CARRIER_OCR1A    159U    /* 16 MHz / (2 * (159 + 1)) = 50.0 kHz */
#define RX_THRESH_ADC    200U    /* ~0.98 V @ 5.0 V AVcc */
#define BURST_START_TICK 50U     /* ~5.0 ms */
#define BURST_END_TICK   150U    /* ~15.0 ms */

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static void carrier_on(void) {
    OCR1A = CARRIER_OCR1A;
    TCCR1A = (1 << COM1A0);
    TCCR1B = (1 << WGM12) | (1 << CS10);
}

static void carrier_off(void) {
    TCCR1A = 0;
    TCCR1B = 0;
    PORTB &= (uint8_t)~(1 << PB1);
}

int main(void) {
    uint16_t tick = 0U;

    /* PB0 (PLC_RX_VALID) and PB1 (PLC_TX) as outputs, initially LOW */
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1));

    adc_init();

    while (1) {
        if (tick == BURST_START_TICK) {
            carrier_on();
        } else if (tick == BURST_END_TICK) {
            carrier_off();
        }

        uint16_t rx_val = adc_read();
        if (rx_val > RX_THRESH_ADC) {
            PORTB |= (1 << PB0);
        } else {
            PORTB &= (uint8_t)~(1 << PB0);
        }

        _delay_us(48);
        tick++;
    }

    return 0;
}
