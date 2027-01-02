#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * E-Bike 36V Traction Controller with Hall Throttle & Regenerative Braking
 * ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM 8-bit Mode 5 (62.5 kHz) complementary outputs w/ dead-time:
 *     - PB1 (OC1A / do9):  High-side switch (non-inverting)
 *     - PB2 (OC1B / do10): Low-side switch  (inverting, OCR1B = OCR1A + DEAD_TIME)
 * - ADC0 (PC0 / ch16): Hall throttle (0.8V idle -> ADC 164, 3.8V full -> ADC 778)
 * - PD2 (di26): Brake lever switch (HIGH = engage regenerative braking)
 */

#define DEAD_TIME           4U      /* 4 ticks @ 16 MHz = 250 ns */
#define THROTTLE_MIN_ADC    164U    /* 0.8 V idle */
#define THROTTLE_MAX_ADC    778U    /* 3.8 V full throttle */
#define MAX_MOTOR_DUTY      205U    /* ~80% duty */
#define REGEN_DUTY          89U     /* ~35% duty: back-EMF pumps current into 36V bat */

static void set_bridge_duty(uint8_t hs_duty) {
    if (hs_duty > MAX_MOTOR_DUTY) {
        hs_duty = MAX_MOTOR_DUTY;
    }
    uint16_t ls_cmp = (uint16_t)hs_duty + DEAD_TIME;
    if (ls_cmp > 255U) {
        ls_cmp = 255U;
    }
    OCR1A = hs_duty;
    OCR1B = (uint8_t)ls_cmp;
}

static void io_pwm_init(void) {
    /* PD2 = brake lever input */
    DDRD &= ~(1 << PD2);

    /* PB1 (OC1A) and PB2 (OC1B) = complementary PWM outputs */
    DDRB |= (1 << PB1) | (1 << PB2);

    /* Fast PWM 8-bit Mode 5 (WGM12=1, WGM10=1), prescaler 1 (62.5 kHz)
     * OC1A non-inverting (COM1A1=1), OC1B inverting (COM1B1=1, COM1B0=1) */
    set_bridge_duty(0U);
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << COM1B0) | (1 << WGM10);
    TCCR1B = (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    /* AVcc reference (5.0V), ADC0 (PC0) input */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);

    /* Disable digital input buffer on ADC0 */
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
    io_pwm_init();
    adc_init();

    while (1) {
        uint8_t brake = (uint8_t)((PIND & (1 << PD2)) ? 1U : 0U);

        if (brake) {
            /* Regenerative braking: hold low duty so motor back-EMF recharges battery */
            set_bridge_duty(REGEN_DUTY);
        } else {
            uint16_t thr = adc_read();
            uint8_t duty = 0U;

            if (thr > THROTTLE_MIN_ADC) {
                uint32_t span = (uint32_t)(thr - THROTTLE_MIN_ADC);
                uint32_t full = (uint32_t)(THROTTLE_MAX_ADC - THROTTLE_MIN_ADC);
                if (span > full) {
                    span = full;
                }
                duty = (uint8_t)((span * MAX_MOTOR_DUTY) / full);
            }
            set_bridge_duty(duty);
        }
    }

    return 0;
}
