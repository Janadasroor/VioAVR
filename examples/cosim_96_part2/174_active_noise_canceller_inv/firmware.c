#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Active Noise Cancellation (ANC) Feedforward Anti-Noise Inverter
 * ATmega328P @ 16 MHz
 *
 * - ADC0 (PC0, channel=16) : Reference mic (2.5V + 200 Hz cabin engine hum)
 * - PB1 (OC1A, do9)        : 62.5 kHz Fast PWM anti-noise speaker output
 * - PB0 (do8)              : ANC_ON enable switch (OFF 0..10ms, ON 10..25ms)
 *
 * Performs low-latency 180-degree feedforward inversion around 2.5V midscale.
 */

#define PWM_TOP         255U    /* 16 MHz / 256 = 62.5 kHz Fast PWM */
#define PWM_MID         128L    /* 2.50 V midscale */
#define REF_MID_ADC     512L    /* 2.50 V @ 5.0 V AVcc */
#define ANC_ENABLE_ITER 650U    /* ~10.0 ms @ ~15 us/loop */

static void pwm_init(void) {
    DDRB |= (1 << PB1);
    ICR1 = PWM_TOP;
    OCR1A = (uint16_t)PWM_MID;
    /* Fast PWM Mode 14 (ICR1 TOP), non-inverting on OC1A */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Prescaler 16 -> 1 MHz ADC clock (~13 us/conversion for low phase lag) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2);
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    uint16_t iter = 0U;
    uint8_t anc_on = 0U;

    /* PB0 (ANC_ON) output, initially LOW */
    DDRB |= (1 << PB0);
    PORTB &= (uint8_t)~(1 << PB0);

    pwm_init();
    adc_init();

    while (1) {
        uint16_t ref_adc = adc_read();

        if (!anc_on) {
            iter++;
            if (iter >= ANC_ENABLE_ITER) {
                anc_on = 1U;
                PORTB |= (1 << PB0);
            }
            OCR1A = (uint16_t)PWM_MID;
        } else {
            /* 180-degree inverted anti-noise signal centered at 2.5V */
            int32_t err = (int32_t)ref_adc - REF_MID_ADC;
            int32_t inv = PWM_MID - (err / 8L);
            if (inv > (int32_t)PWM_TOP) {
                inv = (int32_t)PWM_TOP;
            } else if (inv < 0L) {
                inv = 0L;
            }
            OCR1A = (uint16_t)inv;
        }
    }

    return 0;
}
