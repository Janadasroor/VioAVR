#include <avr/io.h>
#include <stdint.h>

/* End-to-End Class-D Audio Amplifier Firmware (ATmega328P @ 16 MHz)
 *
 * Input:  ADC0 (PC0 = external_id 16 in avr_cosim) biased at 2.5V via avr_adc_bridge
 * Output: Timer1 Phase-Correct PWM (Mode 8, TOP = ICR1 = 400 -> 20 kHz carrier)
 *           PB1 (OC1A, do9):  Leg A HIGH / Leg B LOW  (non-inverting)
 *           PB2 (OC1B, do10): Leg A LOW  / Leg B HIGH (inverting)
 *         Hardware dead-time: 20 ticks = 1.25 us
 *
 * ADC0 polls with prescaler /8 (2 MHz ADC clock) and maps 10-bit [0..1023]
 * to PWM duty [0..400].
 */
#define PWM_TOP   400
#define DT_TICKS  20

static inline void apply_duty(uint16_t d) {
    uint16_t a = (d > DT_TICKS) ? (d - DT_TICKS) : 0;
    uint16_t b = (d + DT_TICKS < PWM_TOP) ? (d + DT_TICKS) : PWM_TOP;
    OCR1A = a;
    OCR1B = b;
}

int main(void) {
    DDRB |= (1 << PB1) | (1 << PB2);

    ICR1 = PWM_TOP;
    apply_duty(PWM_TOP / 2);
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << COM1B0);
    TCCR1B = (1 << WGM13) | (1 << CS10);

    /* ADC0, AVcc reference (5V), prescaler /8 (2 MHz ADC clock) */
    ADMUX  = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS1) | (1 << ADPS0);

    while (1) {
        ADCSRA |= (1 << ADSC);
        while (ADCSRA & (1 << ADSC)) {
        }
        uint16_t sample = ADC;
        uint16_t duty = (uint16_t)(((uint32_t)sample * 25U) >> 6);
        apply_duty(duty);
    }
}
