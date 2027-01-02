#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * 120Vrms / 60Hz Zero-Cross Detected Phase-Angle AC TRIAC Dimmer
 * MCU: ATmega328P @ 16 MHz
 *
 * Zero-cross input : PD2 (INT0), rising edge triggered
 * Dimmer setpoint  : PC0 (ADC0), 0..5V (1.5V dim -> 3.5V bright)
 * TRIAC gate output: PB1 (OC1A GPIO), 200 us firing pulse
 */

#define PULSE_TICKS      50U      /* 50 * 4 us = 200 us gate pulse */
#define DELAY_MIN_TICKS  200U     /* 0.8 ms minimum firing delay */
#define DELAY_MAX_TICKS  1800U    /* 7.2 ms maximum firing delay */

typedef enum {
    STATE_IDLE = 0,
    STATE_DELAY,
    STATE_PULSE
} dimmer_state_t;

static volatile uint16_t g_delay_ticks = 1400U;
static volatile dimmer_state_t g_state = STATE_IDLE;

static void io_init(void)
{
    /* PB1 as output, initially LOW */
    DDRB  |= (1U << DDB1);
    PORTB &= (uint8_t)~(1U << PORTB1);

    /* PD2 (INT0) as input */
    DDRD  &= (uint8_t)~(1U << DDD2);
}

static void timer1_init(void)
{
    /* CTC mode (WGM12 = 1), stopped initially */
    TCCR1A = 0;
    TCCR1B = (1U << WGM12);
    TIMSK1 = (1U << OCIE1A);
}

static void extint0_init(void)
{
    /* INT0 rising edge */
    EICRA = (1U << ISC01) | (1U << ISC00);
    EIMSK = (1U << INT0);
}

static void adc_init(void)
{
    /* AVcc reference, channel ADC0 (PC0) */
    ADMUX  = (1U << REFS0);
    /* Enable ADC, prescaler 64 -> 250 kHz ADC clock */
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS1);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

ISR(INT0_vect)
{
    /* Cancel any lingering pulse and arm firing delay */
    PORTB &= (uint8_t)~(1U << PORTB1);
    TCNT1  = 0;
    OCR1A  = g_delay_ticks;
    TIFR1 |= (1U << OCF1A);
    g_state = STATE_DELAY;
    /* Start Timer1 with prescaler 64 (4 us/tick) */
    TCCR1B = (1U << WGM12) | (1U << CS11) | (1U << CS10);
}

ISR(TIMER1_COMPA_vect)
{
    if (g_state == STATE_DELAY) {
        /* Fire 200 us gate pulse on PB1 */
        PORTB |= (1U << PORTB1);
        TCNT1  = 0;
        OCR1A  = PULSE_TICKS;
        g_state = STATE_PULSE;
    } else {
        /* End gate pulse and stop Timer1 until next zero-cross */
        PORTB &= (uint8_t)~(1U << PORTB1);
        TCCR1B = (1U << WGM12);
        g_state = STATE_IDLE;
    }
}

int main(void)
{
    io_init();
    timer1_init();
    extint0_init();
    adc_init();

    /* Discard initial dummy conversion */
    (void)adc_read_ch0();

    sei();

    for (;;) {
        uint16_t adc = adc_read_ch0();

        /* Map ADC (0..1023) inversely to delay: higher setpoint -> shorter delay -> brighter */
        int32_t delay = 2000L - (((int32_t)adc * 1800L) / 1023L);
        if (delay < (int32_t)DELAY_MIN_TICKS) {
            delay = (int32_t)DELAY_MIN_TICKS;
        } else if (delay > (int32_t)DELAY_MAX_TICKS) {
            delay = (int32_t)DELAY_MAX_TICKS;
        }

        uint8_t sreg = SREG;
        cli();
        g_delay_ticks = (uint16_t)delay;
        SREG = sreg;
    }

    return 0;
}
