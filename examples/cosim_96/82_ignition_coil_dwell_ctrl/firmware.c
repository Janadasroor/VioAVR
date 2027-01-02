#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

/*
 * Automotive Inductive Ignition Coil Dwell Controller
 *   Primary: L_p = 5 mH, R_tot = 1.0 ohm (0.8 coil + 0.1 shunt + 0.1 switch)
 *   Battery sense on ADC0 (PC0): V_bat / 4 (30k / 10k divider)
 *     14.0 V -> 3.50 V -> 717 counts
 *   Target primary charge current: ~6.5 A
 *   Compensated dwell (approx): dwell_us = 2,223,000 / adc_raw
 *     at 14.0 V (adc=717) -> 3100 us -> I_pri ≈ 6.47 A
 *     at 12.0 V (adc=614) -> 3620 us
 *     at 10.0 V (adc=512) -> 4340 us
 *   Clamped to [1500 us, 4800 us] for coil thermal safety.
 */
#define DWELL_NUM       2223000UL
#define DWELL_MIN_US    1500U
#define DWELL_MAX_US    4800U

static void gpio_init(void) {
    /* PB0 (IGBT gate) output, initially OFF */
    PORTB &= (uint8_t)~(1U << PB0);
    DDRB  |= (uint8_t)(1U << PB0);

    /* PD2 (crank trigger) input */
    DDRD  &= (uint8_t)~(1U << PD2);
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    /* Prescaler = 32 (500 kHz ADC clock @ 16 MHz) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

static uint16_t compute_dwell_us(uint16_t vbat_adc) {
    if (vbat_adc < 400U) {
        return DWELL_MAX_US;
    }
    uint32_t d = DWELL_NUM / (uint32_t)vbat_adc;
    if (d < DWELL_MIN_US) {
        d = DWELL_MIN_US;
    } else if (d > DWELL_MAX_US) {
        d = DWELL_MAX_US;
    }
    return (uint16_t)d;
}

static void delay_us_var(uint16_t us) {
    while (us >= 100U) {
        _delay_us(100);
        us -= 100U;
    }
    while (us >= 10U) {
        _delay_us(10);
        us -= 10U;
    }
}

int main(void) {
    uint8_t prev_trig = 0U;

    gpio_init();
    adc_init();

    while (1) {
        uint8_t trig = (uint8_t)((PIND & (uint8_t)(1U << PD2)) ? 1U : 0U);

        /* Detect rising edge of crank trigger on PD2 */
        if (trig && !prev_trig) {
            uint16_t vbat_adc = adc_read0();
            uint16_t dwell_us = compute_dwell_us(vbat_adc);

            /* Turn ON IGBT to charge ignition coil primary */
            PORTB |= (uint8_t)(1U << PB0);
            delay_us_var(dwell_us);

            /* Turn OFF IGBT to fire high-voltage secondary spark */
            PORTB &= (uint8_t)~(1U << PB0);
        }

        prev_trig = trig;
    }

    return 0;
}
