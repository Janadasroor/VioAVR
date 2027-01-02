/*
 * 12V 4-Wire PC/Server Cooling Fan Thermal PWM + Tachometer Controller
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM (Mode 14, TOP=ICR1=639) on PB1 (OC1A) at 25 kHz
 * - ADC0 (PC0) samples 10k/10k-NTC thermal divider (30C -> 75C)
 * - Linearly ramps PWM duty 25% -> 95% with rising temperature
 * - Counts 2-PPR open-collector tach pulses on PD2 (INT0)
 * - Asserts Fan-OK LED on PB0 once tachometer pulses are confirmed
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP         639U     /* 16 MHz / (1 * (639 + 1)) = 25 kHz */
#define DUTY_MIN        160U     /* 25% of 640 */
#define DUTY_MAX        608U     /* 95% of 640 */
#define DUTY_SPAN       (DUTY_MAX - DUTY_MIN)

/*
 * 10k pull-up to 5V, 10k NTC (B=3950K) to GND:
 *   30C: R_ntc ~= 8.05k -> V ~= 2.23V -> ADC ~= 456
 *   75C: R_ntc ~= 1.48k -> V ~= 0.65V -> ADC ~= 132
 */
#define ADC_TEMP_LOW    456U
#define ADC_TEMP_HIGH   132U
#define ADC_TEMP_SPAN   (ADC_TEMP_LOW - ADC_TEMP_HIGH)

#define TACH_OK_THRESH  2U

static volatile uint16_t tach_pulses = 0U;

ISR(INT0_vect)
{
    uint16_t count = tach_pulses + 1U;
    tach_pulses = count;
    if (count >= TACH_OK_THRESH) {
        PORTB |= (1U << PB0);    /* Fan-OK LED ON */
    }
}

ISR(ADC_vect)
{
    uint16_t adc_val = ADC;
    uint16_t duty;

    if (adc_val >= ADC_TEMP_LOW) {
        duty = DUTY_MIN;
    } else if (adc_val <= ADC_TEMP_HIGH) {
        duty = DUTY_MAX;
    } else {
        uint32_t delta = (uint32_t)(ADC_TEMP_LOW - adc_val);
        duty = DUTY_MIN + (uint16_t)((delta * (uint32_t)DUTY_SPAN) / (uint32_t)ADC_TEMP_SPAN);
    }

    OCR1A = duty;

    /* Start next ADC conversion */
    ADCSRA |= (1U << ADSC);
}

static void io_pwm_init(void)
{
    /* PB0 = Fan-OK LED output (initially OFF), PB1 = OC1A PWM output */
    DDRB |= (1U << PB0) | (1U << PB1);
    PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1));

    /* Fast PWM Mode 14: TOP = ICR1, non-inverting OC1A, prescaler = 1 */
    TCCR1A = (1U << COM1A1) | (1U << WGM11);
    TCCR1B = (1U << WGM13) | (1U << WGM12) | (1U << CS10);
    ICR1 = PWM_TOP;
    OCR1A = DUTY_MIN;
}

static void tach_int0_init(void)
{
    /* PD2 (INT0) input with internal pull-up */
    DDRD &= (uint8_t)~(1U << PD2);
    PORTD |= (1U << PD2);

    /* Trigger INT0 on falling edge of open-collector tach pulse */
    EICRA = (1U << ISC01);
    EIMSK = (1U << INT0);
}

static void adc_init(void)
{
    /* AVCC reference (5V), right-adjusted, ADC0 (PC0) */
    ADMUX = (1U << REFS0);
    DIDR0 = (1U << ADC0D);

    /* Enable ADC, interrupt enable, prescaler = 128 (125 kHz) */
    ADCSRA = (1U << ADEN) | (1U << ADIE) |
             (1U << ADPS2) | (1U << ADPS1) | (1U << ADPS0);
    ADCSRA |= (1U << ADSC);
}

int main(void)
{
    io_pwm_init();
    tach_int0_init();
    adc_init();
    sei();

    for (;;) {
        /* Control handled by ADC_vect and INT0_vect ISRs */
    }
}
