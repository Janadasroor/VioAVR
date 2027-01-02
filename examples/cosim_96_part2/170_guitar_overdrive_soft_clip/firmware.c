#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Digitally Controlled Guitar Overdrive Pedal
 * (AVR Gain-Stage Switch + Anti-Parallel Diode Soft Clipper)
 * Target: ATmega328P @ 16 MHz
 *
 * - PD2 (di26): Footswitch mode input (0 = Clean bypass, 1 = Overdrive)
 * - PB0 (do8) : SW_OD analog switch control (0 = Clean path, 1 = Overdrive path)
 * - PB1 (do9) : LED_OD overdrive status indicator LED
 * - ADC0 (PC0, ch 16): Output level monitor (2.5 V centered audio)
 */

static void io_init(void) {
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= ~((1 << PB0) | (1 << PB1));
    DDRD &= ~(1 << PD2);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/sample) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

int main(void) {
    io_init();
    adc_init();

    volatile uint16_t level_sample = 0;

    while (1) {
        if (PIND & (1 << PD2)) {
            /* Overdrive mode: engage diode soft-clipper stage & light LED */
            PORTB |= (1 << PB0) | (1 << PB1);
        } else {
            /* Clean bypass mode */
            PORTB &= ~((1 << PB0) | (1 << PB1));
        }

        /* Continuously monitor audio output level on ADC0 */
        level_sample = adc_read();
        (void)level_sample;
    }

    return 0;
}
