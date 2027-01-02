#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Pin assignments:
 *   PB1 (do9)  -> OC1A 50 kHz PWM driving low-side wiper motor MOSFET
 *   PD2 (di26) -> Park-position limit switch (HIGH when parked)
 *   PC0 (ADC0) -> Optical rain sensor (0.5 V dry, 4.0 V heavy rain)
 */
#define PARK_SW_BIT     (1U << PD2)

#define PWM_TOP         319U    /* 50 kHz Fast PWM @ 16 MHz */
#define PWM_DUTY_FAST   256U    /* 80% duty: heavy rain fast wipe */
#define PWM_DUTY_PARK   160U    /* 50% duty: return-to-park sweep */

#define RAIN_ON_ADC     512U    /* 2.5 V */
#define RAIN_OFF_ADC    307U    /* 1.5 V */

enum wiper_state {
    WIPER_PARKED  = 0,
    WIPER_FAST    = 1,
    WIPER_PARKING = 2
};

static void pwm_init(void) {
    DDRB |= (uint8_t)(1U << PB1);
    ICR1 = PWM_TOP;
    OCR1A = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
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
    enum wiper_state state = WIPER_PARKED;
    uint8_t left_park = 0U;

    DDRD &= (uint8_t)~PARK_SW_BIT;
    pwm_init();
    adc_init();

    while (1) {
        uint16_t rain_adc = adc_read0();
        uint8_t parked = (uint8_t)((PIND & PARK_SW_BIT) ? 1U : 0U);

        if (!parked) {
            left_park = 1U;
        }

        switch (state) {
            case WIPER_PARKED:
                OCR1A = 0U;
                if (rain_adc >= RAIN_ON_ADC) {
                    left_park = 0U;
                    OCR1A = PWM_DUTY_FAST;
                    state = WIPER_FAST;
                }
                break;

            case WIPER_FAST:
                OCR1A = PWM_DUTY_FAST;
                if (rain_adc < RAIN_OFF_ADC) {
                    /* Rain stopped: continue driving at park speed until home */
                    OCR1A = PWM_DUTY_PARK;
                    state = WIPER_PARKING;
                }
                break;

            case WIPER_PARKING:
                if (rain_adc >= RAIN_ON_ADC) {
                    OCR1A = PWM_DUTY_FAST;
                    state = WIPER_FAST;
                } else if (left_park && parked) {
                    /* Blade cleanly reached park limit switch: stop motor */
                    OCR1A = 0U;
                    state = WIPER_PARKED;
                } else {
                    OCR1A = PWM_DUTY_PARK;
                }
                break;
        }
    }

    return 0;
}
