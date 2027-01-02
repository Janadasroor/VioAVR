#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Pin assignments on PORTB:
 *   PB0 (do8)  -> SW_LOW (selects ~400 Hz Low-Wah resonant bandpass)
 *   PB1 (do9)  -> SW_HI  (selects ~1.2 kHz High-Wah resonant bandpass)
 *   PB2 (do10) -> OC1B 50 kHz PWM sweep CV tracking expression pedal
 */
#define SW_LOW_BIT      (1U << PB0)
#define SW_HI_BIT       (1U << PB1)
#define CV_PWM_BIT      (1U << PB2)

#define PWM_TOP         319U    /* 50 kHz Fast PWM (320 counts) */

/* Hysteretic band-switch thresholds (AVcc = 5.0 V, 10-bit ADC) */
#define WAH_HI_ADC      550U    /* ~2.69 V */
#define WAH_LO_ADC      470U    /* ~2.29 V */

static void pwm_init(void) {
    DDRB |= (uint8_t)(SW_LOW_BIT | SW_HI_BIT | CV_PWM_BIT);
    PORTB = SW_LOW_BIT;

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1, non-inverting on OC1B (PB2) */
    ICR1 = PWM_TOP;
    OCR1B = 32U;
    TCCR1A = (uint8_t)((1U << COM1B1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    uint8_t hi_band = 0U;

    pwm_init();
    adc_init();

    while (1) {
        uint16_t ped_adc = adc_read0();

        /* Track expression pedal on 50 kHz PWM CV output (PB2 / OC1B) */
        uint16_t duty = (uint16_t)(((uint32_t)ped_adc * (uint32_t)(PWM_TOP + 1U)) >> 10);
        if (duty > PWM_TOP) {
            duty = PWM_TOP;
        }
        OCR1B = duty;

        /* Hysteretic Wah bandpass selector */
        if (!hi_band && ped_adc >= WAH_HI_ADC) {
            PORTB = (uint8_t)((PORTB & (uint8_t)~SW_LOW_BIT) | SW_HI_BIT);
            hi_band = 1U;
        } else if (hi_band && ped_adc <= WAH_LO_ADC) {
            PORTB = (uint8_t)((PORTB & (uint8_t)~SW_HI_BIT) | SW_LOW_BIT);
            hi_band = 0U;
        }
    }

    return 0;
}
