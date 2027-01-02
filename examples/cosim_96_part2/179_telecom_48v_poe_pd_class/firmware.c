#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Pin assignments on PORTB:
 *   PB0 (do8)  -> SW_CLASS (enables classification current sink during 14..21 V)
 *   PB1 (do9)  -> SW_LOAD  (closes hot-swap pass MOSFET when Vpoe > 37 V)
 *   PB2 (do10) -> POE_PG   (Power-Good flag asserted when full 48 V active)
 */
#define SW_CLASS_BIT    (1U << PB0)
#define SW_LOAD_BIT     (1U << PB1)
#define POE_PG_BIT      (1U << PB2)

/*
 * Divider: 110k / 10k -> Vfb = Vpoe / 12 (AVcc = 5.0 V, 10-bit ADC):
 *   8 V  -> 0.667 V -> 137 counts (Detection)
 *   14 V -> 1.167 V -> 239 counts (Classification min)
 *   18 V -> 1.500 V -> 307 counts (Classification nominal)
 *   21 V -> 1.750 V -> 358 counts (Classification max)
 *   37 V -> 3.083 V -> 631 counts (UVLO / Full-power turn-on)
 *   48 V -> 4.000 V -> 819 counts (Nominal 48 V)
 */
#define CLASS_MIN_ADC   239U
#define CLASS_MAX_ADC   358U
#define PWR_ON_ADC      631U
#define PWR_OFF_ADC     580U    /* ~34 V UVLO hysteresis */

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    uint8_t pwr_on = 0U;

    DDRB |= (uint8_t)(SW_CLASS_BIT | SW_LOAD_BIT | POE_PG_BIT);
    PORTB = 0U;
    adc_init();

    while (1) {
        uint16_t v_adc = adc_read0();
        uint8_t out = 0U;

        /* Classification current sink active ONLY in 14..21 V window */
        if (v_adc >= CLASS_MIN_ADC && v_adc <= CLASS_MAX_ADC) {
            out |= SW_CLASS_BIT;
        }

        /* Hot-swap pass MOSFET and Power-Good flag with UVLO hysteresis */
        if (!pwr_on && v_adc > PWR_ON_ADC) {
            pwr_on = 1U;
        } else if (pwr_on && v_adc < PWR_OFF_ADC) {
            pwr_on = 0U;
        }

        if (pwr_on) {
            out |= (uint8_t)(SW_LOAD_BIT | POE_PG_BIT);
        }

        PORTB = out;
    }

    return 0;
}
