#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Source switch outputs on PORTB:
 *   PB0 (do8)  -> SW_PV   (Solar)
 *   PB1 (do9)  -> SW_BAT  (Battery)
 *   PB2 (do10) -> SW_GRID (Grid Adapter)
 */
#define SW_PV_BIT       (1U << PB0)
#define SW_BAT_BIT      (1U << PB1)
#define SW_GRID_BIT     (1U << PB2)
#define SW_ALL_MASK     ((uint8_t)(SW_PV_BIT | SW_BAT_BIT | SW_GRID_BIT))

/*
 * Feedback dividers: 30k / 10k -> Vfb = V / 4.
 * With AVcc = 5.0 V, 10-bit ADC (204.8 counts/V at pin -> 51.2 counts/V at source):
 *   Solar:   14.0 V -> 717 counts;  12.0 V -> 614;  11.5 V -> 588;   6.0 V -> 307
 *   Battery: 12.6 V -> 645 counts;  11.8 V -> 604;  11.2 V -> 573;  10.5 V -> 538
 *   Bus:     12.0 V -> 614 counts
 */
#define PV_ON_ADC       614U    /* 12.0 V */
#define PV_OFF_ADC      588U    /* 11.5 V */
#define BAT_ON_ADC      604U    /* 11.8 V */
#define BAT_OFF_ADC     573U    /* 11.2 V */

enum source_sel {
    SRC_PV   = 0,
    SRC_BAT  = 1,
    SRC_GRID = 2
};

static void adc_init(void) {
    /* Reference = AVcc (5.0 V), start on ADC0 */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Enable ADC, prescaler = 32 (500 kHz ADC clock @ 16 MHz) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

static void select_source_mbb(enum source_sel src) {
    uint8_t bit = SW_GRID_BIT;
    if (src == SRC_PV) {
        bit = SW_PV_BIT;
    } else if (src == SRC_BAT) {
        bit = SW_BAT_BIT;
    }

    /* Make-before-break: assert new switch before clearing previous */
    PORTB |= bit;
    PORTB = (uint8_t)((PORTB & (uint8_t)~SW_ALL_MASK) | bit);
}

int main(void) {
    uint8_t pv_ok = 1U;
    uint8_t bat_ok = 1U;
    enum source_sel active = SRC_PV;

    DDRB |= SW_ALL_MASK;
    select_source_mbb(SRC_PV);
    adc_init();

    while (1) {
        uint16_t v_pv  = adc_read(0U);
        uint16_t v_bat = adc_read(1U);
        (void)adc_read(2U); /* Monitor Vbus on ADC2 */

        /* Hysteretic validity checks */
        if (pv_ok) {
            if (v_pv < PV_OFF_ADC) {
                pv_ok = 0U;
            }
        } else if (v_pv >= PV_ON_ADC) {
            pv_ok = 1U;
        }

        if (bat_ok) {
            if (v_bat < BAT_OFF_ADC) {
                bat_ok = 0U;
            }
        } else if (v_bat >= BAT_ON_ADC) {
            bat_ok = 1U;
        }

        /* Priority arbitration: Solar -> Battery -> Grid */
        enum source_sel next = SRC_GRID;
        if (pv_ok) {
            next = SRC_PV;
        } else if (bat_ok) {
            next = SRC_BAT;
        }

        if (next != active) {
            active = next;
            select_source_mbb(active);
        }
    }

    return 0;
}
