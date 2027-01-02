#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * 5V Supercapacitor Backup UPS Controller (ATmega328P @ 16 MHz)
 *
 * - PB0 (do8): Main 5V rail isolation switch (1 = connected, 0 = isolated)
 * - PB1 (OC1A / do9): Timer1 Fast PWM (40 kHz) for boost converter
 * - ADC0 (PC0): V_main / 2 sense (5.0V -> 2.5V -> 512; dropout threshold 4.5V -> 461)
 * - ADC1 (PC1): V_load / 2 sense (target 5.0V -> 2.5V -> 512)
 */

#define PWM_TOP         399U    /* 16 MHz / (1 * (399 + 1)) = 40.0 kHz */
#define MAX_DUTY        300U    /* 75% max boost duty cycle */
#define MIN_DUTY        0U
#define FF_DUTY         195L    /* ~49% feedforward seed (2.7V -> 5.35V boost) */

#define VMAIN_DROP_ADC  461     /* 4.50V / 2 = 2.25V */
#define VMAIN_RECV_ADC  481     /* 4.70V / 2 = 2.35V (hysteresis) */
#define TARGET_LOAD_ADC 512     /* 5.00V / 2 = 2.50V */

#define PI_SCALE        64L
#define INT_MAX_SUM     ((int32_t)MAX_DUTY * PI_SCALE)
#define INT_MIN_SUM     0L

static void io_pwm_init(void) {
    /* PB0 = main switch control (start ON), PB1 = boost PWM (start OFF) */
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB |= (1 << PB0);

    /* Timer1 Fast PWM Mode 14: ICR1 TOP, non-inverting OC1A */
    ICR1 = PWM_TOP;
    OCR1A = MIN_DUTY;
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    /* AVcc reference (5.0V) */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);

    /* Disable digital input buffers on ADC0 and ADC1 */
    DIDR0 = (1 << ADC0D) | (1 << ADC1D);
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1 << REFS0) | (ch & 0x07U));
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    uint8_t backup_mode = 0U;
    int32_t integrator = 0;

    io_pwm_init();
    adc_init();

    while (1) {
        int32_t vmain_adc = (int32_t)adc_read(0U);
        int32_t vload_adc = (int32_t)adc_read(1U);

        if (!backup_mode && (vmain_adc < VMAIN_DROP_ADC)) {
            /* Main rail failed: isolate switch immediately & seed boost PI */
            PORTB &= ~(1 << PB0);
            backup_mode = 1U;
            integrator = FF_DUTY * PI_SCALE;
        } else if (backup_mode && (vmain_adc >= VMAIN_RECV_ADC)) {
            /* Main rail recovered: disable boost & reconnect main switch */
            OCR1A = MIN_DUTY;
            PORTB |= (1 << PB0);
            backup_mode = 0U;
            integrator = 0;
        }

        if (backup_mode) {
            int32_t err = TARGET_LOAD_ADC - vload_adc;

            int32_t next_int = integrator + (err * 4L);
            if (next_int > INT_MAX_SUM) {
                next_int = INT_MAX_SUM;
            } else if (next_int < INT_MIN_SUM) {
                next_int = INT_MIN_SUM;
            }
            integrator = next_int;

            int32_t duty = (err / 2L) + (integrator / PI_SCALE);
            if (duty > (int32_t)MAX_DUTY) {
                duty = (int32_t)MAX_DUTY;
            } else if (duty < (int32_t)MIN_DUTY) {
                duty = (int32_t)MIN_DUTY;
            }

            OCR1A = (uint16_t)duty;
        } else {
            OCR1A = MIN_DUTY;
        }
    }

    return 0;
}
