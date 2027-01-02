/*
 * AED Defibrillator High-Voltage Storage Capacitor Flyback Charger (12V -> 180V/200V)
 * VioAVR + VioMATRIXC Co-Simulation Example 159 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 Mode 14 Fast PWM (ICR1 = 319, prescaler = 1 -> 50.0 kHz) on PB1 (OC1A / do9)
 *   - Constant peak-energy pumping (50% duty, Ton = 10 us -> Ipk ~ 6A in Lp = 20 uH)
 *   - ADC0 (PC0, channel=16): divided HV rail V_hv / 60 (180V -> 3.00V -> 614 counts)
 *   - Halts PWM and asserts SHOCK_READY (PB0 / do8) at 180V target, with hysteretic
 *     refresh pulses to hold charge against the 200k bleed resistor
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         319U    /* 16 MHz / 320 = 50.0 kHz Fast PWM */
#define PWM_CHARGE_DUTY 160U    /* 50% duty cycle (10 us ON time) */

/* V_hv / 60 divider, AVcc = 5.0V (10-bit ADC): 180V -> 3.00V -> 614 counts */
#define VHV_TARGET_ADC  614U    /* 180.0 V stop threshold */
#define VHV_REFRESH_ADC 606U    /* ~177.6 V refresh threshold */

static void hw_init(void) {
    /* PB0 (SHOCK_READY, do8) and PB1 (OC1A flyback PWM, do9) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1 = 319, non-inverting OC1A, prescaler = 1 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = PWM_CHARGE_DUTY;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));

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
    uint8_t ready = 0U;
    uint8_t charging = 1U;

    hw_init();

    for (;;) {
        uint16_t v_adc = adc_read_ch0();

        if (v_adc >= VHV_TARGET_ADC) {
            ready = 1U;
            charging = 0U;
            PORTB |= (uint8_t)(1U << PB0); /* Assert SHOCK_READY (do8) */
            OCR1A = 0U;                    /* Halt flyback pumping */
        } else if (ready) {
            /* Maintain charge with hysteretic refresh pulses */
            if (v_adc < VHV_REFRESH_ADC) {
                charging = 1U;
            }
            OCR1A = charging ? PWM_CHARGE_DUTY : 0U;
        } else {
            OCR1A = PWM_CHARGE_DUTY;
        }
    }

    return 0;
}
