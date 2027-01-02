#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Pin assignments on PORTB:
 *   PB0 (do8)  -> CHG_DRV   (5 V charge drive through R_ref = 1 kohm)
 *   PB1 (do9)  -> CAP_OUT   (50 kHz PWM readout, RC-filtered, 1 V/uF)
 *   PB2 (do10) -> DIS_SW    (discharge MOSFET switch across C_DUT)
 *   PB3 (do11) -> MEAS_DONE (high when measurement complete)
 */
#define CHG_DRV_BIT     (1U << PB0)
#define CAP_OUT_BIT     (1U << PB1)
#define DIS_SW_BIT      (1U << PB2)
#define MEAS_DONE_BIT   (1U << PB3)

/* 10-bit ADC thresholds (AVcc = 5.0 V):
 *   Discharge complete: < 0.10 V  -> ADC < 20
 *   1 RC time constant:   3.16 V  -> 63.2% of 5.0 V -> ADC >= 647
 */
#define ADC_DISCH_MAX   20U
#define ADC_TAU_TARGET  647U

/* 50 kHz Fast PWM on OC1A (PB1): TOP = 319 (320 counts) */
#define PWM_TOP         319U
#define TAU_FULLSCALE_US 5000UL /* 5.0 ms (5.0 uF with 1 kohm) -> 5.0 V */

static void adc_init(void) {
    /* Reference = AVcc (5.0 V), ADC0 (PC0) */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Enable ADC, prescaler = 32 (500 kHz ADC clock @ 16 MHz, ~26 us/conv) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

static void start_pwm_readout(uint16_t duty) {
    if (duty > PWM_TOP) {
        duty = PWM_TOP;
    }
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1 = 0U;
    ICR1 = PWM_TOP;
    OCR1A = duty;
    /* Timer1 Mode 14: Fast PWM, TOP = ICR1, non-inverting on OC1A, prescaler = 1 */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

int main(void) {
    DDRB |= (uint8_t)(CHG_DRV_BIT | CAP_OUT_BIT | DIS_SW_BIT | MEAS_DONE_BIT);
    PORTB = 0U;
    adc_init();

    /* 1. Discharge C_DUT below 0.1 V */
    PORTB |= DIS_SW_BIT;
    while (adc_read0() >= ADC_DISCH_MAX) {
        /* Wait for discharge */
    }

    /* 2. Open discharge switch, start Timer1 (prescaler 8 -> 0.5 us/tick), charge via R_ref */
    PORTB &= (uint8_t)~DIS_SW_BIT;
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1 = 0U;
    TCCR1B = (uint8_t)(1U << CS11);
    PORTB |= CHG_DRV_BIT;

    /* 3. Measure RC time constant tau to 63.2% of 5.0 V (3.16 V, ADC >= 647) */
    while (adc_read0() < ADC_TAU_TARGET) {
        /* Polling ADC0 until 1*tau reached */
    }
    uint16_t ticks = TCNT1;
    TCCR1B = 0U;

    /* Stop charging and discharge DUT */
    PORTB &= (uint8_t)~CHG_DRV_BIT;
    PORTB |= DIS_SW_BIT;

    /* 4. Convert tau (0.5 us/tick) to proportional PWM duty (1 V / ms = 1 V / uF) */
    uint32_t tau_us = (uint32_t)ticks / 2UL;
    uint32_t duty = (tau_us * (uint32_t)(PWM_TOP + 1U)) / TAU_FULLSCALE_US;
    start_pwm_readout((uint16_t)duty);

    /* 5. Assert MEAS_DONE high */
    PORTB |= MEAS_DONE_BIT;

    while (1) {
        /* Hold PWM readout and MEAS_DONE flag */
    }

    return 0;
}
