#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Synchronous Lock-In Amplifier Demodulator
 *
 * Reference excitation:
 *   PB0 (do8): 1 kHz square wave (500 us HIGH, 500 us LOW)
 *
 * Sampling & Demodulation:
 *   Timer0 CTC @ 50 us tick (20 kHz sampling, 20 samples per 1 kHz cycle)
 *   ADC0 (PC0, channel 16) with AVcc = 5.0 V reference, prescaler 32 (~26 us)
 *   Synchronous multiply: (+1 if PB0=1, -1 if PB0=0) * (ADC - 512)
 *   Accumulate over each full 1 kHz reference cycle (20 samples), then
 *   smooth with a 2-cycle moving average / low-pass filter to reject the
 *   large 3.7 kHz out-of-band interferer.
 *
 * Recovered Amplitude Output:
 *   PB1 (OC1A, do9): Timer1 8-bit Fast PWM DAC (62.5 kHz, ICR1 = 255)
 *   Scale: 2 * mean_demod (0.3 Vpp -> ~1.22 V, 0.9 Vpp -> ~3.61 V, 3:1 ratio)
 */

#define SAMPLES_PER_HALF    10U
#define SAMPLES_PER_CYCLE   20U
#define ADC_MID             512

static void adc_init(void)
{
    ADMUX = (1U << REFS0);                              /* AVcc ref, ADC0 */
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0); /* /32 = 500 kHz */
}

static uint16_t adc_read(void)
{
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

static void timer0_init_50us(void)
{
    TCCR0A = (1U << WGM01);                 /* CTC mode */
    OCR0A = 99U;                            /* (16 MHz / 8) / 100 = 20 kHz (50 us) */
    TCNT0 = 0U;
    TIFR0 = (1U << OCF0A);
    TCCR0B = (1U << CS01);                  /* prescaler = 8 */
}

static void timer1_pwm_init(void)
{
    /* Fast PWM Mode 14: TOP = ICR1 = 1599 -> 10 kHz on PB1 (OC1A) */
    TCCR1A = (1U << COM1A1) | (1U << WGM11);
    TCCR1B = (1U << WGM13) | (1U << WGM12) | (1U << CS10);
    ICR1 = 1599U;
    OCR1A = 0U;
}

int main(void)
{
    DDRB |= (1U << PB0) | (1U << PB1);
    PORTB |= (1U << PB0);   /* Start reference HIGH */

    adc_init();
    timer1_pwm_init();
    timer0_init_50us();

    uint8_t sample_idx = 0U;
    int8_t ref_sign = 1;
    int32_t cycle_acc = 0;

    /* 3-cycle boxcar average of cycle sums for strong 3.7 kHz rejection */
    int32_t hist[3] = {0, 0, 0};
    uint8_t hist_idx = 0U;
    uint8_t cycles_seen = 0U;

    for (;;) {
        while ((TIFR0 & (1U << OCF0A)) == 0U) {
            /* wait for 50 us sample tick */
        }
        TIFR0 = (1U << OCF0A);

        int16_t val = (int16_t)adc_read() - ADC_MID;
        cycle_acc += (ref_sign > 0) ? (int32_t)val : -(int32_t)val;

        sample_idx++;
        if (sample_idx == SAMPLES_PER_HALF) {
            /* Falling edge of 1 kHz reference */
            PORTB &= ~(1U << PB0);
            ref_sign = -1;
        } else if (sample_idx >= SAMPLES_PER_CYCLE) {
            /* End of full 1 kHz reference cycle: update lock-in output */
            PORTB |= (1U << PB0);
            ref_sign = 1;
            sample_idx = 0U;

            hist[hist_idx] = cycle_acc;
            hist_idx++;
            if (hist_idx >= 3U) {
                hist_idx = 0U;
            }
            if (cycles_seen < 3U) {
                cycles_seen++;
            }
            cycle_acc = 0;

            int32_t sum = hist[0] + hist[1] + hist[2];
            int32_t denom = (int32_t)cycles_seen * (int32_t)SAMPLES_PER_CYCLE;
            int32_t demod_avg = sum / denom;
            if (demod_avg < 0) {
                demod_avg = 0;
            }

            /* Scale x12 into 10 kHz PWM DAC (0..1599):
             * 0.3 Vpp (~31 counts) -> 372 -> ~1.16 V
             * 0.9 Vpp (~92 counts) -> 1104 -> ~3.45 V */
            int32_t pwm = demod_avg * 12;
            if (pwm > 1599) {
                pwm = 1599;
            }
            OCR1A = (uint16_t)pwm;
        }
    }
}
