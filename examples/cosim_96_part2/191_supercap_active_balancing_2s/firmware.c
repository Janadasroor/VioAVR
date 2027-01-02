/*
 * 2-Series Supercapacitor Stack Active Inductive Charge-Shuttle Balancer
 * VioAVR + VioMATRIXC Co-Simulation Example 191 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 Mode 10 phase-correct complementary PWM (ICR1 = 400 -> 20 kHz, 50 us period)
 *     with 1.0 us dead-time (16 ticks @ 16 MHz):
 *       PB1 (OC1A / do9)  -> SW_TOP (high-side shuttle switch)
 *       PB2 (OC1B / do10) -> SW_BOT (low-side shuttle switch)
 *   - ADC0 (PC0, channel=16): midpoint voltage V_mid (starts at 1.40 V)
 *   - ADC1 (PC1, channel=17): stack top voltage V_top (4.00 V total)
 *   - Pumps charge from overcharged top cell (2.60 V) to bottom cell (1.40 V)
 *     until |V_top_cell - V_bot_cell| < 0.15 V (~31 counts), then halts switching
 *     and asserts BAL_DONE on PB0 (do8)
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         400U    /* 16 MHz / (2 * 400) = 20.0 kHz phase-correct PWM */
#define DEADTIME        16U     /* 16 ticks = 1.0 us dead-time per edge */
#define BAL_DUTY        192U    /* ~48% duty drives top -> bottom charge shuttle */

/* Stop threshold: |V_top_cell - V_bot_cell| < 0.10 V (20 counts; spec < 0.15 V) */
#define BAL_DONE_ADC    20
#define BAL_REARM_ADC   36      /* ~0.18 V re-arm hysteresis */

static void pwm_enable(void) {
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = BAL_DUTY;
    OCR1B  = BAL_DUTY + DEADTIME;
    /* Non-inverting OC1A (SW_TOP), inverting OC1B (SW_BOT) */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));
}

static void pwm_disable_done(void) {
    /* Disconnect OC1A/OC1B from Timer1 and drive both switches LOW, assert BAL_DONE (PB0) */
    TCCR1A = 0U;
    TCCR1B = 0U;
    PORTB  = (uint8_t)(1U << PB0);
}

static void hw_init(void) {
    /* PB0 (BAL_DONE, do8), PB1 (SW_TOP, do9), PB2 (SW_BOT, do10) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2));
    PORTB = 0U;

    /* ADC: AVcc ref (5.0V), prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));

    pwm_enable();
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    uint8_t balanced = 0U;

    hw_init();

    for (;;) {
        int16_t v_mid = (int16_t)adc_read(0U);
        int16_t v_top = (int16_t)adc_read(1U);

        /* V_top_cell - V_bot_cell = (v_top - v_mid) - v_mid = v_top - 2 * v_mid */
        int16_t diff = (int16_t)(v_top - (2 * v_mid));
        if (diff < 0) {
            diff = -diff;
        }

        if (!balanced && (diff <= BAL_DONE_ADC)) {
            balanced = 1U;
            pwm_disable_done();
        } else if (balanced && (diff >= BAL_REARM_ADC)) {
            balanced = 0U;
            PORTB &= (uint8_t)~(1U << PB0);
            pwm_enable();
        }
    }

    return 0;
}
