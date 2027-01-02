#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Dual-channel 50 kHz Fast PWM on Timer1 (Mode 14, ICR1 = 319):
 *   PB1 (OC1A / do9)  -> HEAT drive
 *   PB2 (OC1B / do10) -> COOL drive
 */
#define PWM_TOP         319U

/*
 * PCR temperature sensor on ADC0 (0.04 V/C, AVcc = 5.0 V):
 *   Denature 95 C -> 3.80 V -> 778 counts (0..8 ms)
 *   Anneal   55 C -> 2.20 V -> 451 counts (8..16 ms)
 *   Extend   72 C -> 2.88 V -> 590 counts (16..24 ms)
 */
#define TEMP_DENATURE   778
#define TEMP_ANNEAL     451
#define TEMP_EXTEND     590

/* Stage duration in 20 us PWM cycles: 400 * 20 us = 8.0 ms */
#define STAGE_CYCLES_1  400U    /* 8 ms */
#define STAGE_CYCLES_2  800U    /* 16 ms */

/* Q8 fixed-point bidirectional PI gains */
#define KP_Q8           280     /* ~1.09 duty counts per ADC LSB */
#define KI_Q8           8       /* ~0.03 duty counts per (ADC LSB * step) */
#define INT_LIM_Q8      ((int32_t)PWM_TOP << 7)

static void pwm_init(void) {
    DDRB |= (uint8_t)((1U << PB1) | (1U << PB2));
    ICR1 = PWM_TOP;
    OCR1A = 0U;
    OCR1B = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << COM1B1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
    TIFR1 = (uint8_t)(1U << TOV1);
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    /* Prescaler = 16 (1 MHz ADC clock @ 16 MHz, ~13 us/conv -> fits inside 20 us PWM cycle) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2));
}

static uint16_t adc_read0(void) {
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    uint16_t pwm_cycles = 0U;
    int32_t integ_q8 = 0;
    int16_t target = TEMP_DENATURE;

    pwm_init();
    adc_init();

    while (1) {
        /* Count 20 us PWM overflow flags for exact 8 ms / 16 ms stage timing */
        while ((TIFR1 & (uint8_t)(1U << TOV1)) == 0U) {
            /* Wait for next 20 us frame */
        }
        TIFR1 = (uint8_t)(1U << TOV1);
        if (pwm_cycles < 65000U) {
            pwm_cycles++;
        }

        if (pwm_cycles < STAGE_CYCLES_1) {
            target = TEMP_DENATURE;
        } else if (pwm_cycles < STAGE_CYCLES_2) {
            target = TEMP_ANNEAL;
        } else {
            target = TEMP_EXTEND;
        }

        int16_t v_adc = (int16_t)adc_read0();
        int32_t err = (int32_t)target - (int32_t)v_adc;

        integ_q8 += err * (int32_t)KI_Q8;
        if (integ_q8 > INT_LIM_Q8) {
            integ_q8 = INT_LIM_Q8;
        } else if (integ_q8 < -INT_LIM_Q8) {
            integ_q8 = -INT_LIM_Q8;
        }

        int32_t cmd = ((err * (int32_t)KP_Q8) + integ_q8) >> 8;
        if (cmd > (int32_t)PWM_TOP) {
            cmd = (int32_t)PWM_TOP;
        } else if (cmd < -(int32_t)PWM_TOP) {
            cmd = -(int32_t)PWM_TOP;
        }

        if (cmd >= 0) {
            OCR1A = (uint16_t)cmd;
            OCR1B = 0U;
        } else {
            OCR1A = 0U;
            OCR1B = (uint16_t)(-cmd);
        }
    }

    return 0;
}
