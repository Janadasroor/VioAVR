/*
 * Programmable 5V / 9V / 12V USB-PD Variable Output Synchronous Buck Stage
 * Target: ATmega328P @ 16 MHz
 *
 * - 20V USB-PD input bus -> 50 kHz Phase-Correct PWM (Mode 10, TOP=ICR1=160)
 *   - PB1 (OC1A / do9):  High-side switch (non-inverting)
 *   - PB2 (OC1B / do10): Low-side switch  (inverting, with dead-time)
 * - ADC0 (PC0, channel=16): Vout / 4 feedback (30k/10k divider)
 * - ADC1 (PC1, channel=17): PDO profile select (<1.75V -> 5V, <3.25V -> 9V, >=3.25V -> 12V)
 * - Smooth reference slew + feedforward + fixed-point PI compensator
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP         160U     /* 16 MHz / (2 * 160) = 50 kHz Phase-Correct */
#define DEAD_TIME       2U       /* 125 ns per switching edge */
#define DUTY_MIN        4U
#define DUTY_MAX        152U     /* 95% max duty */

/* Vout/4 targets on 5.0V AVCC 10-bit ADC */
#define VREF_5V_ADC     256      /* 1.25V -> 5.0V */
#define VREF_9V_ADC     460      /* 2.25V -> 9.0V */
#define VREF_12V_ADC    614      /* 3.00V -> 12.0V */

/* Profile-select thresholds on ADC1 */
#define PDO_TH_5_9      358U     /* ~1.75V */
#define PDO_TH_9_12     665U     /* ~3.25V */

#define SLEW_STEP       16       /* Smooth reference slew per Vout sample */

/* Fixed-point PI gains (scaled by 1/64) — well-damped for Q~24 LC tank */
#define KP_GAIN         2L
#define KI_GAIN         1L
#define PI_SHIFT        6
#define INTEG_MAX       (32L << PI_SHIFT)
#define INTEG_MIN       (-32L << PI_SHIFT)

static volatile uint8_t  adc_tick     = 0U;
static volatile uint8_t  adc_mux_ch   = 0U;
static volatile int16_t  vref_target  = VREF_5V_ADC;
static volatile int16_t  vref_slew    = 0;
static volatile int32_t  integ_acc    = 0L;

static void update_buck_pwm(int16_t adc_vout)
{
    /* Slew reference smoothly toward active PDO target */
    int16_t sp = vref_slew;
    int16_t tgt = vref_target;
    if (sp < tgt) {
        sp += SLEW_STEP;
        if (sp > tgt) {
            sp = tgt;
        }
    } else if (sp > tgt) {
        sp -= SLEW_STEP;
        if (sp < tgt) {
            sp = tgt;
        }
    }
    vref_slew = sp;

    int16_t err = sp - adc_vout;

    int32_t next_integ = integ_acc + (KI_GAIN * (int32_t)err);
    if (next_integ > INTEG_MAX) {
        next_integ = INTEG_MAX;
    } else if (next_integ < INTEG_MIN) {
        next_integ = INTEG_MIN;
    }
    integ_acc = next_integ;

    /* Feedforward: for 20V bus & Vout/4 feedback, ideal OCR1A = sp * 160 / 1023 */
    int32_t ff = ((int32_t)sp * (int32_t)PWM_TOP) / 1023L;
    int32_t pi = ((KP_GAIN * (int32_t)err) + integ_acc) >> PI_SHIFT;
    int32_t duty = ff + pi;

    if (duty < (int32_t)DUTY_MIN) {
        duty = (int32_t)DUTY_MIN;
    } else if (duty > (int32_t)DUTY_MAX) {
        duty = (int32_t)DUTY_MAX;
    }

    uint16_t ocr_hs = (uint16_t)duty;
    uint16_t ocr_ls = ocr_hs + DEAD_TIME;
    if (ocr_ls > PWM_TOP) {
        ocr_ls = PWM_TOP;
    }

    OCR1A = ocr_hs;
    OCR1B = ocr_ls;
}

ISR(ADC_vect)
{
    uint16_t sample = ADC;

    if (adc_mux_ch == 0U) {
        update_buck_pwm((int16_t)sample);
        adc_tick = (uint8_t)((adc_tick + 1U) & 0x03U);
        if (adc_tick == 0U) {
            adc_mux_ch = 1U;
            ADMUX = (1U << REFS0) | 1U;    /* Next: ADC1 (profile select) */
        }
    } else {
        if (sample < PDO_TH_5_9) {
            vref_target = VREF_5V_ADC;
        } else if (sample < PDO_TH_9_12) {
            vref_target = VREF_9V_ADC;
        } else {
            vref_target = VREF_12V_ADC;
        }
        adc_mux_ch = 0U;
        ADMUX = (1U << REFS0);             /* Next: ADC0 (Vout/4) */
    }

    ADCSRA |= (1U << ADSC);
}

static void pwm_init(void)
{
    /* PB1 (OC1A, HS) and PB2 (OC1B, LS) outputs */
    DDRB |= (1U << PB1) | (1U << PB2);
    PORTB &= (uint8_t)~((1U << PB1) | (1U << PB2));

    /* Phase-Correct PWM Mode 10: TOP = ICR1, prescaler = 1 -> 50 kHz */
    TCCR1A = (1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0) | (1U << WGM11);
    TCCR1B = (1U << WGM13) | (1U << CS10);
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    OCR1B  = DEAD_TIME;
}

static void adc_init(void)
{
    ADMUX  = (1U << REFS0);            /* Start on ADC0, AVCC ref */
    DIDR0  = (1U << ADC0D) | (1U << ADC1D);
    /* Prescaler 64 (250 kHz ADC clock -> ~52 us/sample, ~104 us per Vout update) */
    ADCSRA = (1U << ADEN) | (1U << ADIE) | (1U << ADPS2) | (1U << ADPS1);
    ADCSRA |= (1U << ADSC);
}

int main(void)
{
    pwm_init();
    adc_init();
    sei();

    for (;;) {
        /* Control executes in ADC_vect ISR */
    }
}
