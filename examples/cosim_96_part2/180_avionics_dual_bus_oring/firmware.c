#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdint.h>

/*
 * Example 180: Aerospace Dual-Redundant 28V Avionics Bus OR-ing & Fault Isolator
 * - ADC0 (PC0, ch16): Primary Bus A voltage (V_busA / 10 -> 2.8V @ 28V)
 * - ADC1 (PC1, ch17): Backup Bus B voltage (V_busB / 10 -> 2.8V @ 28V)
 * - ADC2 (PC2, ch18): Load Bus voltage (V_load / 10)
 * - PB0 (do8):  SW_A_EN (Primary Bus A ideal-diode MOSFET)
 * - PB1 (do9):  SW_B_EN (Backup Bus B ideal-diode MOSFET)
 * - PB2 (do10): BUS_A_FAULT (Asserted when Bus A under-voltage/shorted)
 */

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (1 << REFS0) | (ch & 0x07);
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

int main(void) {
    DDRB = (1 << PB0) | (1 << PB1) | (1 << PB2);
    PORTB = (1 << PB0); /* Start on Primary Bus A */

    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);

    uint8_t a_fault = 0;

    for (;;) {
        uint16_t va = adc_read(0); /* 28V -> 2.8V -> ~573 counts; 20V -> ~410 counts */
        uint16_t vb = adc_read(1);

        if (!a_fault) {
            if (va < 430) { /* Bus A < 21.0V -> fault & isolate */
                a_fault = 1;
            }
        } else {
            if (va > 510) { /* Bus A recovered > 25.0V */
                a_fault = 0;
            }
        }

        uint8_t out = 0;
        if (!a_fault && va >= 430) {
            out |= (1 << PB0); /* Primary A active */
        } else {
            out |= (1 << PB2); /* Flag Bus A fault */
            if (vb >= 430) {
                out |= (1 << PB1); /* Failover to Backup Bus B */
            }
        }
        PORTB = out;
    }
    return 0;
}
