/*
 * Example 156: Electrochemical Blood Glucometer Potentiostat & TIA Reader
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB1 (OC1A, do9)  - 0.40V bias DAC PWM (Timer1 mode 14, 16 kHz, 8% duty)
 *   PB2 (OC1B, do10) - Latched glucose readout PWM (shared Timer1 TOP=999)
 *   PB0 (do8)        - READ_DONE flag (HIGH after Cottrell settling & latch)
 *
 * Input:
 *   PC0 (ADC0, ch 16) - TIA output (Rf = 100k * I_cell)
 *                       Dry strip: ~0.0V (ADC ~0)
 *                       Wet detect: > 0.50V (ADC > 102)
 *                       Cottrell settle: 8.0 ms (128 Timer1 cycles @ 16 kHz)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PIN_READ_DONE     PB0
#define PIN_BIAS_PWM      PB1
#define PIN_READOUT_PWM   PB2

#define PWM_TOP           1599u  /* 16 MHz / (1 * (1599 + 1)) = 10 kHz (100 us) */
#define BIAS_DUTY_50      800u   /* 50% duty -> 2.50V RC avg -> divided to 0.40V */

#define WET_DETECT_ADC    102u   /* 0.50V threshold */
#define SETTLE_CYCLES     80u    /* 80 * 100 us = 8.0 ms Cottrell decay settle */

typedef enum {
    STATE_WAIT_BLOOD = 0,
    STATE_COTTRELL_SETTLE,
    STATE_READ_DONE
} gluc_state_t;

static void gpio_init(void)
{
    DDRB |= (1u << PIN_READ_DONE) | (1u << PIN_BIAS_PWM) | (1u << PIN_READOUT_PWM);
    PORTB &= (uint8_t)~(1u << PIN_READ_DONE);
}

static void timer1_pwm_init(void)
{
    /* Fast PWM mode 14: WGM13:0 = 1110, TOP = ICR1, non-inverting OC1A & OC1B */
    TCCR1A = (1u << COM1A1) | (1u << COM1B1) | (1u << WGM11);
    TCCR1B = (1u << WGM13) | (1u << WGM12) | (1u << CS10);
    ICR1 = PWM_TOP;
    OCR1A = BIAS_DUTY_50;
    OCR1B = 0u;
}

static void adc_init(void)
{
    /* AVcc (5.0V) reference, right-adjusted, channel 0 (PC0/ADC0) */
    ADMUX = (1u << REFS0);
    /* Enable ADC, prescaler 16 (1 MHz ADC clock) */
    ADCSRA = (1u << ADEN) | (1u << ADPS2);
    ADCSRB = 0u;
    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1u << ADC0D);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1u << ADSC);
    while (ADCSRA & (1u << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void)
{
    gluc_state_t state = STATE_WAIT_BLOOD;
    uint16_t settle_cnt = 0u;

    gpio_init();
    adc_init();
    timer1_pwm_init();

    for (;;) {
        /* Sync to 16 kHz Timer1 cycle (62.5 us) */
        while (!(TIFR1 & (1u << TOV1))) {
            /* wait for PWM cycle */
        }
        TIFR1 = (1u << TOV1);

        uint16_t tia_adc = adc_read_ch0();

        switch (state) {
        case STATE_WAIT_BLOOD:
            if (tia_adc >= WET_DETECT_ADC) {
                settle_cnt = 0u;
                state = STATE_COTTRELL_SETTLE;
            }
            break;

        case STATE_COTTRELL_SETTLE:
            if (++settle_cnt >= SETTLE_CYCLES) {
                /* Latch settled glucose readout onto PB2 (OC1B) PWM */
                uint16_t duty = (uint16_t)(((uint32_t)tia_adc * 25u) >> 4u);
                OCR1B = (duty > PWM_TOP) ? PWM_TOP : duty;
                PORTB |= (1u << PIN_READ_DONE);
                state = STATE_READ_DONE;
            }
            break;

        case STATE_READ_DONE:
            /* Hold latched glucose readout & READ_DONE high */
            break;

        default:
            state = STATE_WAIT_BLOOD;
            break;
        }
    }

    return 0;
}
