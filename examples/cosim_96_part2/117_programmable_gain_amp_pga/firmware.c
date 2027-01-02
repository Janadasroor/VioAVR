/*
 * Auto-Ranging Programmable Gain Amplifier (PGA 1x / 4x / 16x)
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Input: 1 kHz AC sensor signal stepped across 3 decades:
 *   50 mVpk  (0..6 ms)   -> Gain 16x (PB0 / do8)  -> 0.80 Vpk (1.60 Vpp)
 *   250 mVpk (6..12 ms)  -> Gain 4x  (PB1 / do9)  -> 1.00 Vpk (2.00 Vpp)
 *   1.2 Vpk  (12..18 ms) -> Gain 1x  (PB2 / do10) -> 1.20 Vpk (2.40 Vpp)
 *
 * ADC0 (PC0 / channel 16): Samples PGA output centered at 2.5 V (512 counts).
 * Immediate peak-threshold step-down prevents clipping; windowed peak check
 * steps gain back up if the input signal shrinks.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define ADC_MID         512      /* 2.5 V virtual ground */
#define THR_STEP_DOWN   380      /* ~1.85 Vpk away from 2.5 V (prevents clipping) */
#define THR_STEP_UP     80       /* ~0.39 Vpk away from 2.5 V (low-signal threshold) */
#define COOLDOWN_N      6U       /* ~156 us blanking after gain switch */
#define WINDOW_N        80U      /* ~2.08 ms (~2 cycles @ 1 kHz) peak-hold window */

/* Gain levels: 0 = 1x (PB2), 1 = 4x (PB1), 2 = 16x (PB0) */
#define GAIN_1X         0U
#define GAIN_4X         1U
#define GAIN_16X        2U

static volatile uint8_t  g_gain = GAIN_16X;
static volatile uint8_t  g_cooldown = 0;
static volatile uint8_t  g_win_cnt = 0;
static volatile uint16_t g_win_peak = 0;

static inline void pga_apply_gain(uint8_t gain)
{
    /* Clear PB0..PB2, then assert exactly one gain-select line */
    uint8_t port = (uint8_t)(PORTB & ~((1U << PB0) | (1U << PB1) | (1U << PB2)));
    if (gain == GAIN_16X) {
        port |= (uint8_t)(1U << PB0); /* G_16 -> do8 */
    } else if (gain == GAIN_4X) {
        port |= (uint8_t)(1U << PB1); /* G_4  -> do9 */
    } else {
        port |= (uint8_t)(1U << PB2); /* G_1  -> do10 */
    }
    PORTB = port;
    g_gain = gain;
    g_cooldown = COOLDOWN_N;
    g_win_peak = 0;
    g_win_cnt = 0;
}

ISR(ADC_vect)
{
    int16_t sample = (int16_t)ADC;
    int16_t diff = sample - ADC_MID;
    uint16_t mag = (uint16_t)((diff < 0) ? -diff : diff);

    if (g_cooldown > 0U) {
        g_cooldown--;
        return;
    }

    /* Fast step-down to prevent ADC clipping */
    if (mag >= THR_STEP_DOWN && g_gain > GAIN_1X) {
        pga_apply_gain((uint8_t)(g_gain - 1U));
        return;
    }

    /* Track window peak for potential step-up */
    if (mag > g_win_peak) {
        g_win_peak = mag;
    }

    uint8_t cnt = (uint8_t)(g_win_cnt + 1U);
    if (cnt >= WINDOW_N) {
        if (g_win_peak < THR_STEP_UP && g_gain < GAIN_16X) {
            pga_apply_gain((uint8_t)(g_gain + 1U));
        } else {
            g_win_peak = 0;
            g_win_cnt = 0;
        }
    } else {
        g_win_cnt = cnt;
    }
}

static void gpio_init(void)
{
    DDRB |= (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2));
    pga_apply_gain(GAIN_16X);
    g_cooldown = 0; /* Ready immediately on first samples */
}

static void adc_init(void)
{
    /* AVCC (5.0 V) reference, ADC0 (PC0), right-adjusted */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Free-running auto-trigger (ADTS2:0 = 000) */
    ADCSRB = 0;
    /* Prescaler = 32 (500 kHz ADC clock -> 26 us per conversion) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADSC) | (1U << ADATE) |
                       (1U << ADIE) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void)
{
    gpio_init();
    adc_init();
    sei();

    for (;;) {
        /* Auto-ranging runs in ISR(ADC_vect) */
    }
}
