#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Automotive DRL / Turn-Signal Dual-Mode LED Driver with Open-Load Fault Detection
 * MCU: ATmega328P @ 16 MHz
 *
 * Turn input     : PD2 (di26), HIGH activates turn-signal mode
 * White DRL PWM  : PB1 (OC1A / do9), Timer1 8-bit Fast PWM 62.5 kHz
 *                  100% duty in DRL mode, auto-dimmed to 25% in Turn mode
 * Amber Turn LED : PB0 (do8), flashed at 500 Hz (1.5 ms ON / 0.5 ms OFF) for sim
 * Open-load sense: PC0 (ADC0, ch 16), 1 ohm shunt on amber LED string
 * LAMP_FAULT flag: PB2 (do10), latched HIGH if open-load detected during ON pulse
 */

#define DRL_DUTY_FULL    255U    /* 100% brightness */
#define DRL_DUTY_DIM     64U     /* ~25% brightness */
#define OPEN_LOAD_ADC    30U     /* ~0.146 V / 0.146 A threshold */

/* Timer0 tick at 2 kHz (0.5 ms/tick) for turn-signal flash cadence */
#define TURN_ON_TICKS    3U      /* 1.5 ms ON */
#define TURN_PERIOD_TICKS 4U     /* 2.0 ms total period (1.5 ms ON / 0.5 ms OFF) */

static volatile uint8_t g_tick_05ms = 0U;

static void io_init(void)
{
    /* PB0 (turn), PB1 (DRL PWM), PB2 (LAMP_FAULT) as outputs */
    DDRB  |= (1U << DDB0) | (1U << DDB1) | (1U << DDB2);
    PORTB &= (uint8_t)~((1U << PORTB0) | (1U << PORTB2));

    /* PD2 as input (Turn Signal command) */
    DDRD  &= (uint8_t)~(1U << DDD2);
}

static void pwm_init(void)
{
    /* Timer1 Fast PWM 8-bit (mode 5), non-inverting OC1A (PB1), prescaler=1 -> 62.5 kHz */
    TCCR1A = (1U << COM1A1) | (1U << WGM10);
    TCCR1B = (1U << WGM12) | (1U << CS10);
    OCR1A  = DRL_DUTY_FULL;
}

static void timer0_init(void)
{
    /* CTC mode, prescaler 64 -> 250 kHz; OCR0A = 124 -> 2 kHz (0.5 ms tick) */
    TCCR0A = (1U << WGM01);
    OCR0A  = 124U;
    TIMSK0 = (1U << OCIE0A);
    TCCR0B = (1U << CS01) | (1U << CS00);
}

static void adc_init(void)
{
    /* AVcc reference (5.0V), prescaler 32 -> 500 kHz ADC clock */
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
    g_tick_05ms++;
}

int main(void)
{
    uint8_t turn_active_prev = 0U;
    uint8_t flash_start_tick = 0U;
    uint8_t fault_latched    = 0U;

    io_init();
    pwm_init();
    timer0_init();
    adc_init();

    /* Discard initial dummy conversion */
    (void)adc_read_ch0();

    sei();

    for (;;) {
        uint8_t turn_cmd = (PIND & (1U << PIND2)) ? 1U : 0U;

        if (turn_cmd) {
            /* Auto-dim DRL to 25% while turn signal is active */
            OCR1A = DRL_DUTY_DIM;

            if (!turn_active_prev) {
                /* Start turn flash immediately ON on rising edge */
                flash_start_tick = g_tick_05ms;
                turn_active_prev = 1U;
            }

            uint8_t phase = (uint8_t)((uint8_t)(g_tick_05ms - flash_start_tick) % TURN_PERIOD_TICKS);
            if (phase < TURN_ON_TICKS) {
                PORTB |= (1U << PORTB0);
                /* Check 1 ohm shunt current during ON pulse */
                uint16_t i_adc = adc_read_ch0();
                if (i_adc < OPEN_LOAD_ADC) {
                    fault_latched = 1U;
                }
            } else {
                PORTB &= (uint8_t)~(1U << PORTB0);
            }
        } else {
            /* DRL-only mode: 100% brightness, turn LED off */
            OCR1A = DRL_DUTY_FULL;
            PORTB &= (uint8_t)~(1U << PORTB0);
            turn_active_prev = 0U;
        }

        if (fault_latched) {
            PORTB |= (1U << PORTB2);
        }
    }

    return 0;
}
