/*
 * Smart Irrigation Solenoid Valve Controller
 * (Soil Moisture Closed-Loop + Peak-and-Hold Coil Drive)
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * ADC0 (PC0 / channel 16): Soil moisture sensor (0.8 V dry -> 3.5 V wet).
 * Timer1 OC1A (PB1 / do9): 10 kHz Fast PWM driving low-side solenoid MOSFET.
 *   - Pull-in: 100% duty for 2 ms when v_soil < 1.5 V (307 counts).
 *   - Hold:    40% duty while watering until v_soil >= 3.5 V (717 counts).
 *   - Shutoff: 0% duty once target moisture is reached.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP         1599U    /* 16 MHz / (1 * 1600) = 10 kHz */
#define DUTY_PULLIN     1599U    /* 100% duty (peak pull-in) */
#define DUTY_HOLD       640U     /* 40% duty (energy-saving hold) */
#define DUTY_OFF        0U       /* 0% duty (valve closed) */

#define ADC_DRY_THR     307      /* 1.5 V / 5.0 V * 1024 */
#define ADC_WET_THR     717      /* 3.5 V / 5.0 V * 1024 */
#define PULLIN_MS       2U       /* 2 ms pull-in duration */

#define STATE_IDLE      0U
#define STATE_PULLIN    1U
#define STATE_HOLD      2U

static volatile uint8_t g_state = STATE_IDLE;
static volatile uint8_t g_pullin_ms = 0;

static inline void valve_set_duty(uint16_t duty)
{
    OCR1A = duty;
}

ISR(TIMER0_COMPA_vect)
{
    if (g_state == STATE_PULLIN) {
        uint8_t ms = (uint8_t)(g_pullin_ms + 1U);
        g_pullin_ms = ms;
        if (ms >= PULLIN_MS) {
            g_state = STATE_HOLD;
            valve_set_duty(DUTY_HOLD);
        }
    }
}

ISR(ADC_vect)
{
    int16_t adc = (int16_t)ADC;
    uint8_t st = g_state;

    if (st == STATE_IDLE) {
        if (adc < ADC_DRY_THR) {
            g_state = STATE_PULLIN;
            g_pullin_ms = 0;
            valve_set_duty(DUTY_PULLIN);
        }
    } else {
        /* STATE_PULLIN or STATE_HOLD */
        if (adc >= ADC_WET_THR) {
            g_state = STATE_IDLE;
            valve_set_duty(DUTY_OFF);
        }
    }
}

static void pwm_init(void)
{
    PORTB &= (uint8_t)~(1U << PB1);
    DDRB  |= (uint8_t)(1U << PB1);

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1 = 1599 (10 kHz), OC1A non-inverting */
    ICR1  = PWM_TOP;
    OCR1A = DUTY_OFF;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void timer0_init(void)
{
    /* CTC mode, prescaler = 64 -> 250 kHz; OCR0A = 249 -> 1 ms tick */
    TCCR0A = (uint8_t)(1U << WGM01);
    OCR0A  = 249U;
    TIMSK0 = (uint8_t)(1U << OCIE0A);
    TCCR0B = (uint8_t)((1U << CS01) | (1U << CS00));
}

static void adc_init(void)
{
    /* AVCC (5.0 V) reference, ADC0 (PC0), right-adjusted */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Free-running auto-trigger (ADTS2:0 = 000) */
    ADCSRB = 0;
    /* Prescaler = 32 (500 kHz ADC clock -> 26 us per conversion) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADSC) | (1U << ADATE) |
                       (1U << ADIE) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void)
{
    pwm_init();
    timer0_init();
    adc_init();
    sei();

    for (;;) {
        /* Soil moisture loop and peak-and-hold timing run in ISRs */
    }
}
