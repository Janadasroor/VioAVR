/*
 * Example 132: Smart HEPA Air Purifier (PM2.5 Sensor & Auto-Turbo Fan)
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB1 (OC1A, do9) - BLDC fan PWM drive (Timer1 Fast PWM mode 14, 50 kHz)
 *                     Quiet = 25%, Medium = 60%, Turbo = 95%
 *   PB0 (do8)       - AQI_ALERT indicator (HIGH during high PM2.5 / Turbo)
 *
 * Input:
 *   PC0 (ADC0, ch 16) - Optical PM2.5 dust sensor voltage (0.8V clean -> 4.0V smoke)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PIN_AQI_ALERT     PB0
#define PIN_FAN_PWM       PB1

#define PWM_TOP           1599u  /* 16 MHz / (1 * (1599 + 1)) = 10 kHz */
#define DUTY_QUIET        400u   /* 25% of 1600 -> ~3.0V fan */
#define DUTY_MEDIUM       960u   /* 60% of 1600 -> ~7.2V fan */
#define DUTY_TURBO        1520u  /* 95% of 1600 -> ~11.4V fan */

/* Hysteresis thresholds (5.0V AVcc, 10-bit ADC) */
#define PM_MED_ON         260u   /* ~1.27V */
#define PM_MED_OFF        220u   /* ~1.07V */
#define PM_TURBO_ON       450u   /* ~2.20V */
#define PM_TURBO_OFF      360u   /* ~1.76V */

typedef enum {
    MODE_QUIET = 0,
    MODE_MEDIUM,
    MODE_TURBO
} fan_mode_t;

static void gpio_init(void)
{
    DDRB |= (1u << PIN_AQI_ALERT) | (1u << PIN_FAN_PWM);
    PORTB &= (uint8_t)~(1u << PIN_AQI_ALERT);
}

static void timer1_pwm_init(void)
{
    /* Fast PWM mode 14: WGM13:0 = 1110, TOP = ICR1, non-inverting OC1A */
    TCCR1A = (1u << COM1A1) | (1u << WGM11);
    TCCR1B = (1u << WGM13) | (1u << WGM12) | (1u << CS10);
    ICR1 = PWM_TOP;
    OCR1A = DUTY_QUIET;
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
    fan_mode_t mode = MODE_QUIET;

    gpio_init();
    adc_init();
    timer1_pwm_init();

    for (;;) {
        while (!(TIFR1 & (1u << TOV1))) {
            /* sync to 50 kHz PWM period */
        }
        TIFR1 = (1u << TOV1);

        uint16_t pm_adc = adc_read_ch0();

        switch (mode) {
        case MODE_QUIET:
            if (pm_adc >= PM_TURBO_ON) {
                mode = MODE_TURBO;
            } else if (pm_adc >= PM_MED_ON) {
                mode = MODE_MEDIUM;
            }
            break;

        case MODE_MEDIUM:
            if (pm_adc >= PM_TURBO_ON) {
                mode = MODE_TURBO;
            } else if (pm_adc <= PM_MED_OFF) {
                mode = MODE_QUIET;
            }
            break;

        case MODE_TURBO:
            if (pm_adc <= PM_MED_OFF) {
                mode = MODE_QUIET;
            } else if (pm_adc <= PM_TURBO_OFF) {
                mode = MODE_MEDIUM;
            }
            break;

        default:
            mode = MODE_QUIET;
            break;
        }

        if (mode == MODE_TURBO) {
            OCR1A = DUTY_TURBO;
            PORTB |= (1u << PIN_AQI_ALERT);
        } else if (mode == MODE_MEDIUM) {
            OCR1A = DUTY_MEDIUM;
            PORTB &= (uint8_t)~(1u << PIN_AQI_ALERT);
        } else {
            OCR1A = DUTY_QUIET;
            PORTB &= (uint8_t)~(1u << PIN_AQI_ALERT);
        }
    }

    return 0;
}
