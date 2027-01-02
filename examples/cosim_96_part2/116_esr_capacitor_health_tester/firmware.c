/*
 * Example 116: In-Circuit Electrolytic Capacitor ESR Health Tester
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB1 (OC1A, do9) - 50 kHz square-wave excitation (50% duty, Timer1 mode 14)
 *   PB0 (do8)       - CAP_GOOD indicator (HIGH when ESR is healthy)
 *   PB2 (do10)      - ESR_FAULT indicator (HIGH when ESR is degraded)
 *
 * Input:
 *   PC0 (ADC0, ch 16) - 10x amplified precision peak-detector voltage across DUT
 *                       Healthy (0.2 ohm): ~0.10V -> ADC ~20
 *                       Degraded (8.0 ohm): ~3.1-3.4V -> ADC ~635-700
 *                       Threshold: ADC >= 200 (~0.98V, ~2.0 ohm ESR)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PIN_CAP_GOOD      PB0
#define PIN_EXC_PWM       PB1
#define PIN_ESR_FAULT     PB2

#define PWM_TOP           319u   /* 16 MHz / (1 * (319 + 1)) = 50 kHz */
#define PWM_DUTY_50       160u   /* 50% duty square pulse */

#define ESR_FAULT_ADC     200u   /* ~0.98V peak-detector threshold */
#define ESR_GOOD_ADC      160u   /* Hysteresis lower bound (~0.78V) */
#define DEBOUNCE_SAMPLES  4u

static void gpio_init(void)
{
    DDRB |= (1u << PIN_CAP_GOOD) | (1u << PIN_EXC_PWM) | (1u << PIN_ESR_FAULT);
    PORTB &= (uint8_t)~((1u << PIN_CAP_GOOD) | (1u << PIN_ESR_FAULT));
}

static void timer1_pwm_init(void)
{
    /* Fast PWM mode 14: WGM13:0 = 1110, TOP = ICR1, non-inverting OC1A */
    TCCR1A = (1u << COM1A1) | (1u << WGM11);
    TCCR1B = (1u << WGM13) | (1u << WGM12) | (1u << CS10);
    ICR1 = PWM_TOP;
    OCR1A = PWM_DUTY_50;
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
    uint8_t fault_state = 0u;
    uint8_t high_cnt = 0u;
    uint8_t low_cnt = 0u;

    gpio_init();
    adc_init();
    timer1_pwm_init();

    for (;;) {
        while (!(TIFR1 & (1u << TOV1))) {
            /* sync to 50 kHz excitation cycle */
        }
        TIFR1 = (1u << TOV1);

        uint16_t adc_val = adc_read_ch0();

        if (!fault_state) {
            if (adc_val >= ESR_FAULT_ADC) {
                if (++high_cnt >= DEBOUNCE_SAMPLES) {
                    fault_state = 1u;
                    high_cnt = 0u;
                }
            } else {
                high_cnt = 0u;
            }
        } else {
            if (adc_val <= ESR_GOOD_ADC) {
                if (++low_cnt >= DEBOUNCE_SAMPLES) {
                    fault_state = 0u;
                    low_cnt = 0u;
                }
            } else {
                low_cnt = 0u;
            }
        }

        if (fault_state) {
            PORTB = (uint8_t)((PORTB & ~(1u << PIN_CAP_GOOD)) | (1u << PIN_ESR_FAULT));
        } else {
            PORTB = (uint8_t)((PORTB & ~(1u << PIN_ESR_FAULT)) | (1u << PIN_CAP_GOOD));
        }
    }

    return 0;
}
