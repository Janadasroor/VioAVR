#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Example 83: Automotive 14.4V Alternator Rotor Field-Current Voltage Regulator
 * MCU: ATmega328P @ 16 MHz
 *
 * Pin mapping:
 *   PB1 (do9, OC1A) : 20 kHz Fast PWM gate drive to rotor field switch
 *   PC0 (ADC0/ch16) : Bus voltage sense divider (V_bus / 4 -> 3.60 V @ 14.4 V)
 *
 * Control:
 *   PI loop updated every 200 us (4 PWM cycles @ 20 kHz) regulating V_bus = 14.4 V
 *   across a 5 A -> 20 A vehicle load step at t = 6 ms.
 */

#define PWM_TOP         799
#define DUTY_MIN        40    /*   5% */
#define DUTY_MAX        760   /*  95% */
#define ADC_TARGET      737   /* 14.4 V / 4 = 3.60 V -> 3.60/5.0*1024 = 737 */

static volatile uint8_t sample_flag = 0;
static volatile uint8_t ovf_div = 0;

ISR(TIMER1_OVF_vect)
{
    ovf_div++;
    if (ovf_div >= 4) {
        ovf_div = 0;
        sample_flag = 1;
    }
}

static void adc_init(void)
{
    /* AVcc reference (5 V), ADC0 (PC0) */
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler = 64 (250 kHz ADC clock -> ~52 us conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);
}

static uint16_t adc_read0(void)
{
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

int main(void)
{
    /* PB1 (OC1A) output */
    DDRB |= (1 << PB1);
    PORTB &= (uint8_t)~(1 << PB1);

    adc_init();

    /* Timer1 Fast PWM mode 14 (TOP = ICR1 = 799 -> 20 kHz), non-inverting OC1A */
    ICR1 = PWM_TOP;
    OCR1A = 420; /* ~52.5% initial pre-excitation */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
    TIMSK1 = (1 << TOIE1);

    sei();

    /* PI state (integrator preloaded near nominal 52.5% duty) */
    int32_t integrator = (int32_t)420 << 8;

    while (1) {
        if (!sample_flag) {
            continue;
        }
        sample_flag = 0;

        int32_t adc = (int32_t)adc_read0();
        int32_t err = (int32_t)ADC_TARGET - adc;

        /* P + I control scaled by 256 (Q8) */
        int32_t p_term = err * 5;
        integrator += err * 12;

        int32_t int_min = (int32_t)DUTY_MIN << 8;
        int32_t int_max = (int32_t)DUTY_MAX << 8;
        if (integrator < int_min) {
            integrator = int_min;
        } else if (integrator > int_max) {
            integrator = int_max;
        }

        int32_t duty = (integrator >> 8) + p_term;
        if (duty < DUTY_MIN) {
            duty = DUTY_MIN;
        } else if (duty > DUTY_MAX) {
            duty = DUTY_MAX;
        }

        OCR1A = (uint16_t)duty;
    }
}
