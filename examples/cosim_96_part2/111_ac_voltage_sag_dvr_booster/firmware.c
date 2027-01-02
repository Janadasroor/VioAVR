/*
 * Dynamic Voltage Restorer (DVR) Series AC Sag Compensator
 * VioAVR + VioMATRIXC Co-Simulation Example 111 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - ADC0 (PC0) senses full-wave rectified grid voltage (|Vgrid| / 4)
 *       12.0 Vpk nominal -> 3.00 V -> 614 ADC counts
 *        7.8 Vpk sag     -> 1.95 V -> 399 ADC counts (35% sag)
 *   - Fast software peak/sag detector detects grid drop below ~10.5 Vpk
 *   - Timer1 Mode 14 Fast PWM on PB1 (OC1A / do9): 2 kHz (ICR1 = 999, prescaler = 8)
 *     drives SW_DVR injection amplitude command proportional to sag depth
 *   - PB0 (do8) asserts SAG_COMP high whenever active sag compensation is engaged
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/* 2 kHz Fast PWM on PB1 (OC1A): 16 MHz / (8 * (999 + 1)) = 2000 Hz */
#define PWM_TOP         999U

/*
 * Grid sense scaling: Vfb = |Vgrid| / 4.0, AVcc = 5.0 V (10-bit ADC):
 *   12.0 Vpk -> 3.00 V -> 614 counts (nominal)
 *   10.5 Vpk -> 2.625 V -> 538 counts (sag threshold)
 *    7.8 Vpk -> 1.95 V -> 399 counts (35% sag)
 */
#define V_ENV_NOM       614U
#define V_ENV_SAG_TH    540U
#define V_ENV_HYST      470U

/*
 * Injection gain: series booster max range = 6.0 Vpk at 100% duty (OCR1A = 1000).
 * For 35% sag: needed V_inj = 12.0 - 7.8 = 4.2 Vpk -> duty = 4.2 / 6.0 = 70% (700).
 * With sag_err = 614 - 399 = 215 counts:
 *   duty = (sag_err * 333) / 102  ~=  702 counts (4.21 Vpk!)
 */
#define INJ_GAIN_NUM    333UL
#define INJ_GAIN_DEN    102UL

/* Full 50 Hz half-cycle window (~10 ms @ ~38 kHz ADC polling) guarantees true peak capture */
#define ENV_WIN_SAMPLES 380U

static void hw_init(void) {
    /* PB0 (SAG_COMP, do8) and PB1 (OC1A / SW_DVR, do9) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1, non-inverting OC1A, prescaler = 8 */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS11));

    /* ADC0 (PC0): AVcc reference, prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    uint16_t v_env = V_ENV_NOM;
    uint16_t peak_win = 0U;
    uint16_t win_cnt = 0U;
    uint8_t  sag_active = 0U;

    hw_init();

    for (;;) {
        uint16_t v_adc = adc_read_ch0();

        /* Track peak over current window; fast-attack on recovery */
        if (v_adc > peak_win) {
            peak_win = v_adc;
        }
        if (v_adc > v_env) {
            v_env = v_adc;
        }

        win_cnt++;
        if (win_cnt >= ENV_WIN_SAMPLES) {
            /* Update envelope estimate at end of window (catches sag onset fast) */
            if (peak_win > 100U) {
                v_env = peak_win;
            }
            peak_win = 0U;
            win_cnt = 0U;
        }

        /* Hysteretic sag detection */
        if (!sag_active && v_env < V_ENV_SAG_TH) {
            sag_active = 1U;
        } else if (sag_active && v_env > V_ENV_HYST) {
            sag_active = 0U;
        }

        if (sag_active) {
            PORTB |= (uint8_t)(1U << PB0); /* Assert SAG_COMP (do8) */
            uint16_t err = (V_ENV_NOM > v_env) ? (V_ENV_NOM - v_env) : 0U;
            uint32_t duty = ((uint32_t)err * INJ_GAIN_NUM) / INJ_GAIN_DEN;
            if (duty > PWM_TOP) {
                duty = PWM_TOP;
            }
            OCR1A = (uint16_t)duty;
        } else {
            PORTB &= (uint8_t)~(1U << PB0); /* Deassert SAG_COMP */
            OCR1A = 0U;
        }
    }

    return 0;
}
