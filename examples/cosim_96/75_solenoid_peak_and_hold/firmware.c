#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Example 75: 24V Industrial Solenoid Peak-and-Hold Driver
 * MCU: ATmega328P @ 16 MHz
 *
 * Pin mapping:
 *   PB1 (do9, OC1A) : 25 kHz Fast PWM gate drive to low-side switch
 *   PD2 (di26)      : Trigger input (active high at t = 1 ms)
 *   PC0 (ADC0/ch16) : 0.5 ohm low-side current shunt sense
 *
 * Timing:
 *   Timer1 Fast PWM mode 14 (TOP = ICR1 = 639), prescaler = 1 -> 25 kHz (40 us period)
 *   Pull-in phase : 100% duty for 4 ms (100 PWM cycles)
 *   Hold phase    :  35% duty steady-state holding
 */

#define PWM_TOP         639U
#define DUTY_PULL_IN    640U   /* 100% */
#define DUTY_HOLD       205U   /*  32% */
#define PULL_IN_CYCLES  100U   /* 100 * 40 us = 4.0 ms */

static volatile uint16_t pwm_ticks = 0;
static volatile uint16_t last_adc = 0;

ISR(TIMER1_OVF_vect)
{
    pwm_ticks++;
}

static void adc_init(void)
{
    /* AVcc reference, channel 0 (PC0) */
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler = 128 (125 kHz ADC clock) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);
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
    /* PB1 (OC1A) output, initially low */
    DDRB |= (1 << PB1);
    PORTB &= (uint8_t)~(1 << PB1);

    /* PD2 trigger input */
    DDRD &= (uint8_t)~(1 << PD2);

    adc_init();

    /* Configure Timer1 Fast PWM (25 kHz) with output initially disconnected */
    ICR1 = PWM_TOP;
    OCR1A = 0;
    TCCR1A = (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
    TIMSK1 = (1 << TOIE1);
    sei();

    /* Wait for trigger on PD2 */
    while (!(PIND & (1 << PD2))) {
    }

    /* Start pull-in phase: 100% duty on OC1A (PB1) */
    cli();
    pwm_ticks = 0;
    sei();
    OCR1A = DUTY_PULL_IN;
    TCCR1A = (1 << COM1A1) | (1 << WGM11);

    /* Hold 100% duty for 4 ms while sampling current shunt on ADC0 */
    while (1) {
        uint16_t ticks;
        cli();
        ticks = pwm_ticks;
        sei();
        if (ticks >= PULL_IN_CYCLES) {
            break;
        }
        last_adc = adc_read0();
    }

    /* Transition to energy-saving 35% PWM holding duty */
    OCR1A = DUTY_HOLD;

    while (1) {
        last_adc = adc_read0();
    }
}
