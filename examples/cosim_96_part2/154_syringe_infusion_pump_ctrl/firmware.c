#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Medical Syringe Infusion Pump Controller
 * (Constant Flow-Rate DC Motor + Occlusion Pressure Shutoff)
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 255) on PB1 (OC1A / do9): 62.5 kHz
 * - PB0 (do8)         : OCCLUSION_ALM latched alarm output
 * - ADC0 (PC0, ch 16) : v_flow tachometer (target 2.50 V = 512 counts)
 * - ADC1 (PC1, ch 17) : v_occ line pressure sensor (alarm > 3.50 V = 717 counts)
 */

#define PWM_TOP         255U
#define FLOW_TARGET     512      /* 2.50 V / 5.00 V * 1024 */
#define OCC_THRESH      717U     /* 3.50 V / 5.00 V * 1024 */

/* Fixed-point PI gains (Q8 scaling) */
#define KP_Q8           64       /* 0.25 counts / LSB */
#define KI_Q8           12       /* ~0.047 counts / (LSB * sample) */
#define I_MIN           0L
#define I_MAX           ((int32_t)PWM_TOP << 8)

static void gpio_init(void) {
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= ~(1 << PB0);
}

static void pwm_init(void) {
    ICR1 = PWM_TOP;
    OCR1A = 64;     /* ~25% initial duty */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (1 << REFS0) | (ch & 0x0F);
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

int main(void) {
    gpio_init();
    pwm_init();
    adc_init();

    int32_t integ = 64L << 8;
    uint8_t occ_latched = 0;

    while (1) {
        uint16_t v_occ = adc_read(1);
        if (occ_latched || v_occ >= OCC_THRESH) {
            occ_latched = 1;
            OCR1A = 0;              /* halt motor immediately */
            PORTB |= (1 << PB0);    /* latch OCCLUSION_ALM */
            continue;
        }

        int32_t v_flow = (int32_t)adc_read(0);
        int32_t error = FLOW_TARGET - v_flow;

        int32_t p_term = KP_Q8 * error;
        int32_t next_integ = integ + (KI_Q8 * error);
        if (next_integ > I_MAX) {
            next_integ = I_MAX;
        } else if (next_integ < I_MIN) {
            next_integ = I_MIN;
        }

        int32_t duty = (p_term + next_integ) >> 8;
        if (duty > (int32_t)PWM_TOP) {
            duty = (int32_t)PWM_TOP;
            if (error < 0) {
                integ = next_integ;
            }
        } else if (duty < 0) {
            duty = 0;
            if (error > 0) {
                integ = next_integ;
            }
        } else {
            integ = next_integ;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
