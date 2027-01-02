#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Automatic Power-Factor Correction (APFC) 3-Step Capacitor Bank Controller
 * ATmega328P @ 16 MHz
 *
 * - Binary-weighted AC capacitor stages:
 *     PB0 (do8) : C1 = 100 uF
 *     PB1 (do9) : C2 = 200 uF
 *     PB2 (do10): C3 = 400 uF
 * - Zero-crossing comparator inputs:
 *     PD2 (di26): Voltage zero-crossing (V_ZC)
 *     PD3 (di27): Line current zero-crossing (I_ZC)
 * - Timer1 (prescaler 8 -> 2 MHz, 0.5 us/tick) measures lagging phase delay
 *   from V_ZC rising edge to I_ZC rising edge and steps capacitor bank in
 *   until phase lag is below threshold (PF > 0.95).
 */

#define LAG_HIGH_THRES  1600U   /* 0.80 ms @ 50 Hz = 14.4 deg (PF ~ 0.968) */
#define LAG_TIMEOUT     12000U  /* 6.0 ms max lag measurement window */
#define MAX_STAGE       7U      /* 3-bit binary bank (0..7) */

static void timer1_init(void) {
    /* Normal mode, prescaler = 8 -> 2 MHz (0.5 us/tick, 32.768 ms full range) */
    TCCR1A = 0;
    TCCR1B = (1 << CS11);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);
    DIDR0 = (1 << ADC0D);
}

static void set_cap_stage(uint8_t stage) {
    PORTB = (uint8_t)((PORTB & ~0x07U) | (stage & 0x07U));
}

static uint16_t measure_lag_ticks(void) {
    /* Wait for V_ZC to be LOW first, then catch rising edge */
    while (PIND & (1 << PD2)) {
        /* wait */
    }
    while (!(PIND & (1 << PD2))) {
        /* wait for V_ZC rising edge */
    }

    TCNT1 = 0;

    /* If I_ZC is already HIGH at V_ZC rising edge, current is in-phase or leading */
    if (PIND & (1 << PD3)) {
        return 0U;
    }

    /* Measure time until I_ZC rises (lagging current) */
    while (!(PIND & (1 << PD3))) {
        if (TCNT1 >= LAG_TIMEOUT) {
            return LAG_TIMEOUT;
        }
    }

    return TCNT1;
}

int main(void) {
    uint8_t stage = 0U;

    /* PB0..PB2 outputs (all stages OFF initially) */
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2);
    set_cap_stage(0U);

    /* PD2 (V_ZC) and PD3 (I_ZC) as inputs */
    DDRD &= (uint8_t)~((1 << PD2) | (1 << PD3));

    timer1_init();
    adc_init();

    /* Hold stage 0 for 1 full cycle (~20 ms) so uncompensated baseline is visible */
    (void)measure_lag_ticks();

    while (1) {
        uint16_t lag = measure_lag_ticks();

        if (lag > LAG_HIGH_THRES && stage < MAX_STAGE) {
            stage++;
            set_cap_stage(stage);
        }
    }

    return 0;
}
