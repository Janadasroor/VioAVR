/*
 * Example 105: Single-Phase Software PLL Grid Synchronizer
 *              (50 Hz AC Zero-Cross & Phase-Locked Reference)
 * MCU: ATmega328P @ 16 MHz
 *
 * Input:
 *   PC0 (ADC0, channel = 16): Vfb = 2.5V + 0.15 * Vgrid (Vgrid = 10 Vpk @ 50 Hz)
 *     Midpoint = 2.50 V -> ADC = 512, peak swing = +/- 307 counts.
 *
 * Outputs:
 *   PB1 (OC1A, do9):  Synchronized 50 Hz SPWM reference (10 kHz carrier, Mode 14)
 *   PB0 (do8):        PLL_LOCK indicator (HIGH when phase error settles)
 *
 * Algorithm:
 *   - Timer1 Fast PWM Mode 14: TOP = ICR1 = 1599 -> 10 kHz (100 us tick)
 *   - PLL updates every 5 ticks (500 us -> fs = 2 kHz, 40 samples/cycle at 50 Hz)
 *   - Multiplicative phase detector: pd = x * cos(theta)
 *   - 20-sample (10 ms) moving average cancels the 2*f (100 Hz) double-frequency ripple
 *   - PI loop filter drives a 32-bit NCO phase accumulator
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         1599u        /* 16 MHz / 1600 = 10 kHz PWM carrier */
#define PWM_MID         800          /* 50% duty cycle (2.5V DC midpoint) */
#define PWM_DIV_TICKS   5u           /* 5 * 100 us = 500 us -> fs = 2000 Hz */

/* 32-bit NCO nominal increment for 50 Hz at fs = 2000 Hz:
 * 50 / 2000 * 2^32 = 107374182 */
#define PHASE_INC_NOM   107374182UL

/* Start with a 45-degree initial phase offset so lock acquisition is exercised */
#define PHASE_INIT      0x20000000UL

/* Phase lead trim (0 = aligned within ~1-2 deg of grid zero-crossing) */
#define PHASE_LEAD      0UL

/* 20-sample moving average spans exactly 10 ms (one half-cycle at 50 Hz) */
#define MAF_LEN         20u

/* Lock detector parameters */
#define LOCK_ERR_THRESH 18
#define LOCK_COUNT_REQ  12u

/* 64-entry signed sine table (-127..+127) */
static const int8_t sin_lut[64] = {
       0,   12,   25,   37,   49,   60,   71,   81,
      90,   98,  106,  112,  117,  122,  125,  126,
     127,  126,  125,  122,  117,  112,  106,   98,
      90,   81,   71,   60,   49,   37,   25,   12,
       0,  -12,  -25,  -37,  -49,  -60,  -71,  -81,
     -90,  -98, -106, -112, -117, -122, -125, -126,
    -127, -126, -125, -122, -117, -112, -106,  -98,
     -90,  -81,  -71,  -60,  -49,  -37,  -25,  -12
};

static void timer1_pwm_init(void)
{
    /* PB1 (OC1A, SPWM out) and PB0 (PLL_LOCK) as outputs */
    DDRB |= (1 << PB1) | (1 << PB0);
    PORTB &= ~(1 << PB0);

    ICR1 = PWM_TOP;
    OCR1A = PWM_MID;
    TCNT1 = 0;

    /* Fast PWM Mode 14 (TOP = ICR1), non-inverting OC1A, prescaler = 1 */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
    TIFR1 = (1 << TOV1);
}

static void adc_init(void)
{
    /* AVcc reference (REFS0=1), right-adjusted, channel 0 (PC0/ADC0) */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 16 (1 MHz ADC clock -> ~13 us per conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2);
    ADCSRB = 0;

    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static void update_spwm(uint32_t theta)
{
    uint8_t idx = (uint8_t)(((theta + PHASE_LEAD) >> 26) & 63u);
    int16_t s = (int16_t)sin_lut[idx];
    /* Map -127..+127 to ~165..1435 (~80% modulation depth) */
    int16_t duty = PWM_MID + (s * 5);
    if (duty < 0) {
        duty = 0;
    } else if (duty > (int16_t)PWM_TOP) {
        duty = (int16_t)PWM_TOP;
    }
    OCR1A = (uint16_t)duty;
}

int main(void)
{
    uint32_t theta = PHASE_INIT;
    int32_t freq_integ = 0;
    int16_t maf_buf[MAF_LEN];
    int32_t maf_sum = 0;
    uint8_t maf_idx = 0;
    uint8_t tick_div = 0;
    uint8_t lock_cnt = 0;
    uint8_t locked = 0;
    uint16_t warmup = 0;

    for (uint8_t i = 0; i < MAF_LEN; i++) {
        maf_buf[i] = 0;
    }

    adc_init();
    timer1_pwm_init();

    for (;;) {
        /* Wait for 100 us Timer1 overflow */
        while (!(TIFR1 & (1 << TOV1))) {
            /* wait */
        }
        TIFR1 = (1 << TOV1);

        tick_div++;
        if (tick_div < PWM_DIV_TICKS) {
            continue;
        }
        tick_div = 0;

        /* Sample level-shifted 50 Hz grid signal on ADC0 */
        int32_t x = (int32_t)adc_read_ch0() - 512;

        /* Quadrature phase detector: x * cos(theta) ~= (A/2) * sin(phi_grid - theta) */
        uint8_t cos_idx = (uint8_t)(((theta >> 26) + 16u) & 63u);
        int16_t pd_raw = (int16_t)((x * (int32_t)sin_lut[cos_idx]) >> 7);

        /* 20-sample (10 ms) moving average removes 100 Hz ripple */
        maf_sum -= (int32_t)maf_buf[maf_idx];
        maf_buf[maf_idx] = pd_raw;
        maf_sum += (int32_t)pd_raw;
        maf_idx++;
        if (maf_idx >= MAF_LEN) {
            maf_idx = 0;
        }
        int32_t err = maf_sum / (int32_t)MAF_LEN;

        /* PI loop filter adjusting NCO frequency increment */
        freq_integ += err * 12000L;
        if (freq_integ > 20000000L) {
            freq_integ = 20000000L;
        } else if (freq_integ < -20000000L) {
            freq_integ = -20000000L;
        }

        int32_t delta_inc = (err * 350000L) + freq_integ;
        if (delta_inc > 30000000L) {
            delta_inc = 30000000L;
        } else if (delta_inc < -30000000L) {
            delta_inc = -30000000L;
        }

        theta += (uint32_t)((int32_t)PHASE_INC_NOM + delta_inc);

        /* Update SPWM duty cycle on PB1 (OC1A) */
        update_spwm(theta);

        /* Lock detector: wait for MAF warmup (~10 ms), then require sustained low error */
        if (warmup < MAF_LEN) {
            warmup++;
        } else {
            int32_t abs_err = (err < 0) ? -err : err;
            if (abs_err < LOCK_ERR_THRESH) {
                if (lock_cnt < LOCK_COUNT_REQ) {
                    lock_cnt++;
                }
                if (lock_cnt >= LOCK_COUNT_REQ && !locked) {
                    locked = 1;
                    PORTB |= (1 << PB0);
                }
            } else {
                lock_cnt = 0;
                if (locked) {
                    locked = 0;
                    PORTB &= ~(1 << PB0);
                }
            }
        }
    }

    return 0;
}
