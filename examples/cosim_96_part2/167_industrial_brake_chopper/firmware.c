/*
 * VFD DC-Link Dynamic Braking Chopper (Regenerative Overvoltage Clamp)
 * VioAVR + VioMATRIXC Co-Simulation Example 167 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - ADC0 (PC0, channel=16): divided DC-link bus V_dc / 20
 *       47.3 V nominal -> 2.365 V -> 484 ADC counts
 *       54.0 V clamp   -> 2.700 V -> 553 ADC counts
 *       52.5 V release -> 2.625 V -> 538 ADC counts
 *   - Timer1 Mode 14 Fast PWM (ICR1 = 399, prescaler = 8 -> 5.0 kHz) on PB1 (OC1A / do9)
 *     drives SW_BRK proportional-hysteretically to clamp V_dc at 54..57 V
 *   - PB0 (do8) asserts BRAKE_ACT high whenever the braking chopper is active
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         399U    /* 16 MHz / (8 * 400) = 5.0 kHz Fast PWM */

#define VDC_ON_ADC      553U    /* 54.0 V turn-on threshold (V_dc / 20) */
#define VDC_OFF_ADC     538U    /* 52.5 V release threshold */
#define VDC_BASE_ADC    548U    /* Proportional ramp zero point (~53.5 V) */
#define BRK_KP          24U     /* ~24 PWM counts / ADC LSB -> full 100% @ ~55.1 V */

static void hw_init(void) {
    /* PB0 (BRAKE_ACT, do8) and PB1 (OC1A / SW_BRK, do9) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1 = 399, non-inverting OC1A, prescaler = 8 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS11));

    /* ADC0 (PC0): AVcc ref (5.0V), prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    uint8_t brake_on = 0U;

    hw_init();

    for (;;) {
        uint16_t v_adc = adc_read_ch0();

        if (!brake_on && (v_adc >= VDC_ON_ADC)) {
            brake_on = 1U;
            PORTB |= (uint8_t)(1U << PB0); /* Assert BRAKE_ACT (do8) */
        } else if (brake_on && (v_adc <= VDC_OFF_ADC)) {
            brake_on = 0U;
            PORTB &= (uint8_t)~(1U << PB0); /* Clear BRAKE_ACT */
        }

        if (brake_on) {
            uint16_t over = (v_adc > VDC_BASE_ADC) ? (v_adc - VDC_BASE_ADC) : 0U;
            uint32_t duty = (uint32_t)over * (uint32_t)BRK_KP;
            if (duty < 120UL) {
                duty = 120UL; /* Minimum 30% braking duty while engaged */
            } else if (duty > PWM_TOP) {
                duty = PWM_TOP;
            }
            OCR1A = (uint16_t)duty;
        } else {
            OCR1A = 0U;
        }
    }

    return 0;
}
