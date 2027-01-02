/*
 * ISO 7637-2 Automotive Load-Dump Surge Protector
 * VioAVR + VioMATRIXC Co-Simulation Example 151 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - ADC0 (PC0, channel=16): divided input rail V_in / 16 (13.5V -> 173, 60V -> 768)
 *   - ADC1 (PC1, channel=17): divided ECU rail   V_ecu / 8  (12.4V -> 318, 24V -> 614)
 *   - PB1 (do9): series pass MOSFET gate (SW_PASS)
 *   - PB0 (do8): SURGE_FAULT flag asserted during active load-dump clamp/disconnect
 *   - Hysteretic over-voltage disconnect with clean debounced reconnect
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/* Over-voltage trip thresholds (AVcc = 5.0V, 10-bit ADC) */
#define VIN_TRIP_ADC    220U    /* ~17.2 V on V_in / 16 divider */
#define VIN_REC_ADC     200U    /* ~15.6 V recovery threshold */
#define VECU_TRIP_ADC   410U    /* ~16.0 V on V_ecu / 8 divider */
#define VECU_REC_ADC    360U    /* ~14.1 V recovery threshold */
#define REC_DEBOUNCE    10U     /* ~0.5 ms stable-rail debounce before reconnect */

static void hw_init(void) {
    /* PB0 (SURGE_FAULT, do8) and PB1 (SW_PASS, do9) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = (uint8_t)(1U << PB1); /* Start with SW_PASS ON, SURGE_FAULT LOW */

    /* ADC: AVcc ref (5.0V), prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    uint8_t fault_active = 0U;
    uint8_t rec_cnt = 0U;

    hw_init();

    for (;;) {
        uint16_t vin_adc  = adc_read(0U);
        uint16_t vecu_adc = adc_read(1U);

        if (!fault_active) {
            if ((vin_adc > VIN_TRIP_ADC) || (vecu_adc > VECU_TRIP_ADC)) {
                fault_active = 1U;
                rec_cnt = 0U;
                PORTB = (uint8_t)(1U << PB0); /* Disconnect SW_PASS, assert SURGE_FAULT */
            }
        } else {
            if ((vin_adc < VIN_REC_ADC) && (vecu_adc < VECU_REC_ADC)) {
                rec_cnt++;
                if (rec_cnt >= REC_DEBOUNCE) {
                    fault_active = 0U;
                    rec_cnt = 0U;
                    PORTB = (uint8_t)(1U << PB1); /* Reconnect SW_PASS, clear SURGE_FAULT */
                }
            } else {
                rec_cnt = 0U;
            }
        }
    }

    return 0;
}
