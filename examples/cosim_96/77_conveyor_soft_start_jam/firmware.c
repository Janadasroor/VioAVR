#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Industrial Conveyor Motor Soft-Starter with Locked-Rotor Jam Detection & Trip
 * MCU: ATmega328P @ 16 MHz
 *
 * Motor PWM    : PB1 (OC1A / do9), Timer1 9-bit Fast PWM Mode 6 (31.25 kHz)
 * Current sense: PC0 (ADC0 / ch 16), 0.25 ohm shunt (1.0V @ 4.0A) + RC filter
 * Jam fault out: PB0 (do8), latched HIGH after >1.0 ms sustained overcurrent
 */

#define PWM_DUTY_TARGET   410U    /* ~80% of 512 (9-bit Fast PWM @ 31.25 kHz) */
#define RAMP_STEP_TICKS   26U     /* 0 -> 410 over ~4.0 ms (16 ticks * 252 us) */
#define JAM_CURR_ADC      205U    /* 1.00 V = 4.0 A across 0.25 ohm shunt */
#define JAM_DEBOUNCE_CNT  5U      /* 5 * 252 us ~ 1.26 ms (>1.0 ms sustained) */

static volatile uint8_t g_tick_flag = 0U;

static void io_init(void)
{
    /* PB0 (JAM_FAULT), PB1 (PWM) as outputs */
    DDRB  |= (1U << DDB0) | (1U << DDB1);
    PORTB &= (uint8_t)~((1U << PORTB0) | (1U << PORTB1));
}

static void pwm_init(void)
{
    /* Timer1 Fast PWM 9-bit (Mode 6: WGM12=1, WGM11=1), TOP=511, prescaler=1 -> 31.25 kHz */
    TCCR1A = (1U << COM1A1) | (1U << WGM11);
    TCCR1B = (1U << WGM12)  | (1U << CS10);
    OCR1A  = 0U;
}

static void timer0_init(void)
{
    /* CTC mode, prescaler=64 (250 kHz), OCR0A=62 -> 252 us tick */
    TCCR0A = (1U << WGM01);
    OCR0A  = 62U;
    TIMSK0 = (1U << OCIE0A);
    TCCR0B = (1U << CS01) | (1U << CS00);
}

static void adc_init(void)
{
    /* AVcc reference (5.0V), channel ADC0 (PC0), prescaler=32 (500 kHz) */
    ADMUX  = (1U << REFS0);
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

ISR(TIMER0_COMPA_vect)
{
    g_tick_flag = 1U;
}

int main(void)
{
    uint16_t duty        = 0U;
    uint8_t  blank_cnt   = 10U;  /* ~2.5 ms post-ramp acceleration settle */
    uint8_t  jam_cnt     = 0U;
    uint8_t  jam_tripped = 0U;

    io_init();
    pwm_init();
    timer0_init();
    adc_init();

    /* Discard initial dummy conversion */
    (void)adc_read_ch0();

    sei();

    for (;;) {
        if (!g_tick_flag) {
            continue;
        }
        g_tick_flag = 0U;

        if (jam_tripped) {
            continue;
        }

        /* Soft-start duty ramp: 0% -> 80% over ~4.0 ms */
        if (duty < PWM_DUTY_TARGET) {
            duty += RAMP_STEP_TICKS;
            if (duty > PWM_DUTY_TARGET) {
                duty = PWM_DUTY_TARGET;
            }
            OCR1A = duty;
            jam_cnt = 0U;
            continue;
        }

        /* Post-ramp inrush blanking while rotor reaches normal speed */
        if (blank_cnt > 0U) {
            blank_cnt--;
            continue;
        }

        /* Read average motor current from 0.25 ohm shunt */
        uint16_t i_adc = adc_read_ch0();
        if (i_adc > JAM_CURR_ADC) {
            jam_cnt++;
            if (jam_cnt >= JAM_DEBOUNCE_CNT) {
                /* Sustained overcurrent (>1 ms): trip motor OFF and assert JAM_FAULT */
                jam_tripped = 1U;
                TCCR1A = 0U;
                OCR1A  = 0U;
                PORTB &= (uint8_t)~(1U << PORTB1);
                PORTB |= (1U << PORTB0);
            }
        } else {
            jam_cnt = 0U;
        }
    }

    return 0;
}
