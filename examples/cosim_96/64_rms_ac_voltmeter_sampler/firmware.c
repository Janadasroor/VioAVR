/*
 * True-RMS AC Voltmeter with Mid-Rail Biasing & Digital Square-Mean-Root
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer0 CTC triggers ADC0 (PC0, channel=16) sampling at exact 10 kHz (100 us)
 * - Input: 500 Hz AC (plus 3rd harmonic) attenuated 1:2 onto 2.5V mid-rail bias
 * - Accumulates sum((adc - 512)^2) over each 20-sample (2.0 ms, 1-cycle) window
 * - Computes integer square root isqrt(sum_sq / 20)
 * - Outputs proportional True-RMS DC on RC-filtered 5 kHz Timer1 PWM DAC
 *   on PB1 (OC1A / do9), scaled to 1.0 V per 1.0 Vrms (0..5V range)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP         399U     /* 16 MHz / (8 * (399 + 1)) = 5 kHz */
#define ADC_MID_RAIL    512      /* 2.500 V on 5.0V AVCC */
#define WIN_SAMPLES     20U      /* 20 * 100 us = 2.0 ms (1 full 500 Hz cycle) */

static volatile uint8_t  sample_cnt = 0U;
static volatile uint32_t sum_sq     = 0UL;
static volatile uint8_t  first_conv = 1U;

static uint16_t isqrt32(uint32_t n)
{
    uint32_t res = 0UL;
    uint32_t bit = 1UL << 30;

    while (bit > n) {
        bit >>= 2;
    }
    while (bit != 0UL) {
        if (n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (uint16_t)res;
}

ISR(TIMER0_COMPA_vect)
{
    if (first_conv != 0U) {
        first_conv = 0U;
        ADCSRA |= (1U << ADSC);
        return;
    }

    int16_t x = (int16_t)ADC - ADC_MID_RAIL;
    uint32_t acc = sum_sq + (uint32_t)((int32_t)x * (int32_t)x);
    uint8_t cnt = (uint8_t)(sample_cnt + 1U);

    if (cnt >= WIN_SAMPLES) {
        uint32_t mean_sq = acc / (uint32_t)WIN_SAMPLES;
        uint16_t rms_adc = isqrt32(mean_sq);

        /*
         * Scale to 1.0 V per 1.0 Vrms on 5.0 V PWM DAC (TOP + 1 = 400):
         *   V_ac_rms = 2 * (5.0 * rms_adc / 1023)
         *   duty     = V_ac_rms / 5.0 = 2 * rms_adc / 1023
         *   OCR1A    = rms_adc * 800 / 1023
         */
        uint32_t ocr = ((uint32_t)rms_adc * 800UL) / 1023UL;
        if (ocr > (uint32_t)PWM_TOP) {
            ocr = (uint32_t)PWM_TOP;
        }
        OCR1A = (uint16_t)ocr;

        acc = 0UL;
        cnt = 0U;
    }

    sum_sq = acc;
    sample_cnt = cnt;

    /* Trigger next ADC conversion (completes in ~52 us < 100 us period) */
    ADCSRA |= (1U << ADSC);
}

static void pwm_dac_init(void)
{
    DDRB |= (1U << PB1);
    PORTB &= (uint8_t)~(1U << PB1);

    /* Fast PWM Mode 14, prescaler = 8 -> 5 kHz */
    TCCR1A = (1U << COM1A1) | (1U << WGM11);
    TCCR1B = (1U << WGM13) | (1U << WGM12) | (1U << CS11);
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
}

static void timer0_10khz_init(void)
{
    /* CTC Mode 2, prescaler = 8 (2 MHz), OCR0A = 199 -> exact 100 us (10 kHz) */
    TCCR0A = (1U << WGM01);
    TCCR0B = (1U << CS01);
    OCR0A  = 199U;
    TIMSK0 = (1U << OCIE0A);
}

static void adc_init(void)
{
    ADMUX  = (1U << REFS0);            /* AVCC ref (5.0V), ADC0 */
    DIDR0  = (1U << ADC0D);
    /* Prescaler = 64 (250 kHz -> ~52 us/sample) */
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS1);
}

int main(void)
{
    pwm_dac_init();
    adc_init();
    timer0_10khz_init();
    sei();

    for (;;) {
        /* Sampling and True-RMS math run in TIMER0_COMPA_vect */
    }
}
