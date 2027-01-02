#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Automated Semiconductor Curve Tracer (Diode I-V Sweep & Knee Voltage Extractor)
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 255): 62.5 kHz
 *     PB1 (OC1A / do9)  : Staircase sweep DAC -> RC filter -> buffer -> R_sense (100 ohm) -> D_DUT
 *     PB2 (OC1B / do10) : VF_OUT latched knee voltage PWM output
 * - PB0 (do8)           : KNEE_FOUND digital flag
 * - ADC0 (PC0, ch 16)   : V_dut (diode anode voltage)
 * - ADC1 (PC1, ch 17)   : V_drive (top of 100 ohm sense resistor)
 *
 * I_dut = (V_drive - V_dut) / 100 ohm.
 * Knee current threshold: 1.0 mA => V_drive - V_dut >= 0.100 V (~21 ADC counts @ 5.0V/1024).
 */

#define PWM_TOP             255U
#define KNEE_DIFF_COUNTS    21U     /* 0.100 V / (5.0 V / 1024) = 20.48 counts -> 1.0 mA */
#define SWEEP_STEP          12U     /* 22 staircase steps 0 -> 255 in ~18 ms */

static void delay_settle(void) {
    /* Busy-wait ~0.6 ms @ 16 MHz so RC filter (tau=0.47 ms) settles */
    for (volatile uint16_t j = 0; j < 400U; j++) {
    }
}

static void gpio_init(void) {
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2);
    PORTB &= ~(1 << PB0);
}

static void pwm_init(void) {
    ICR1 = PWM_TOP;
    OCR1A = 0;      /* sweep DAC starts at 0 V */
    OCR1B = 0;      /* VF_OUT starts at 0 V */
    /* Non-inverting Fast PWM Mode 14 on both OC1A (PB1) and OC1B (PB2) */
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);   /* AVcc reference (5.0 V) */
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read_settled(uint8_t ch) {
    ADMUX = (1 << REFS0) | (ch & 0x0F);
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

int main(void) {
    gpio_init();
    pwm_init();
    adc_init();

    uint8_t knee_found = 0;
    uint16_t sweep = 0;

    while (1) {
        OCR1A = sweep;
        delay_settle();

        uint16_t v_dut = adc_read_settled(0);
        uint16_t v_drive = adc_read_settled(1);

        if (!knee_found && (v_drive > v_dut) && ((v_drive - v_dut) >= KNEE_DIFF_COUNTS)) {
            knee_found = 1;
            /* Latch diode forward voltage onto OC1B (PB2 / VF_OUT): 10-bit -> 8-bit */
            OCR1B = (uint16_t)(v_dut / 4U);
            PORTB |= (1 << PB0);    /* assert KNEE_FOUND */
        }

        if (sweep <= (PWM_TOP - SWEEP_STEP)) {
            sweep += SWEEP_STEP;
        } else {
            sweep = PWM_TOP;
        }
    }

    return 0;
}
