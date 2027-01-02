#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Pin assignments on PORTB:
 *   PB0 (do8)  -> MIST_ON   (active high when misting)
 *   PB1 (do9)  -> OC1A      (50 kHz resonant drive PWM to low-side MOSFET)
 *   PB2 (do10) -> DRY_FAULT (active high when dry-tank fault active)
 */
#define MIST_ON_BIT     (1U << PB0)
#define PWM_OUT_BIT     (1U << PB1)
#define DRY_FAULT_BIT   (1U << PB2)

/* 50 kHz Fast PWM on PB1 (OC1A): TOP = ICR1 = 319 (320 counts), 50% duty */
#define PWM_TOP         319U
#define PWM_DUTY_50     160U

/*
 * Water-level float sensor on ADC0 (PC0 = channel 16), AVcc = 5.0 V:
 *   Full tank: 4.0 V -> 819 counts
 *   Dry tank:  0.5 V -> 102 counts
 */
#define WATER_DRY_ADC   307U    /* 1.5 V */
#define WATER_FULL_ADC  512U    /* 2.5 V */

static void pwm_enable(void) {
    ICR1 = PWM_TOP;
    OCR1A = PWM_DUTY_50;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void pwm_disable(void) {
    TCCR1A = (uint8_t)(1U << WGM11);
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12));
    PORTB &= (uint8_t)~PWM_OUT_BIT;
}

static void adc_init(void) {
    /* Reference = AVcc (5.0 V), ADC0 (PC0) */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Enable ADC, prescaler = 32 (500 kHz ADC clock @ 16 MHz) */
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
    uint8_t misting = 1U;

    DDRB |= (uint8_t)(MIST_ON_BIT | PWM_OUT_BIT | DRY_FAULT_BIT);
    PORTB = MIST_ON_BIT;
    adc_init();
    pwm_enable();

    while (1) {
        uint16_t w_adc = adc_read0();

        if (misting) {
            if (w_adc < WATER_DRY_ADC) {
                /* Dry-tank auto-shutoff: kill PWM, clear MIST_ON, assert DRY_FAULT */
                pwm_disable();
                PORTB = (uint8_t)((PORTB & (uint8_t)~MIST_ON_BIT) | DRY_FAULT_BIT);
                misting = 0U;
            }
        } else if (w_adc >= WATER_FULL_ADC) {
            /* Water restored: clear fault, resume resonant misting */
            PORTB = (uint8_t)((PORTB & (uint8_t)~DRY_FAULT_BIT) | MIST_ON_BIT);
            pwm_enable();
            misting = 1U;
        }
    }

    return 0;
}
