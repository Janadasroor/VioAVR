/*
 * Electro-Pneumatic Proportional Pressure Regulator (Fill/Exhaust Dual Solenoid Valves)
 * VioAVR + VioMATRIXC Co-Simulation Example 168 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Reads chamber pressure transducer v_press on ADC0 (channel=16, 0..5V = 0..100 PSI)
 *   - Reads target pressure setpoint v_set on ADC1 (channel=17):
 *       3.50 V (70 PSI, 0..10 ms) -> 1.50 V (30 PSI, 10..22 ms)
 *   - 3-state mutually-exclusive solenoid control with hysteresis deadband:
 *       PB0 (do8, SW_FILL): opens fill valve when pressure < setpoint
 *       PB1 (do9, SW_EXH):  opens exhaust valve when pressure > setpoint
 *       Both OFF inside deadband -> zero air waste, zero valve chatter
 *   - Proportional fine-pulsing near setpoint prevents overshoot
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdint.h>

/* Deadband hysteresis (1 count = 5.0 / 1024 = 4.88 mV ~ 0.098 PSI) */
#define DEAD_EXIT     10L   /* ~±49 mV (±1.0 PSI) to start filling/exhausting */
#define DEAD_ENTER    4L    /* ~±20 mV (±0.4 PSI) to close valve and hold */
#define COARSE_TH     36L   /* ~±176 mV (±3.5 PSI) threshold for continuous vs pulsed drive */

#define VLV_HOLD      0U
#define VLV_FILL      1U
#define VLV_EXH       2U

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static inline void set_valves(uint8_t mode) {
    /* Strict mutual exclusion: never open fill and exhaust simultaneously */
    if (mode == VLV_FILL) {
        PORTB = (uint8_t)(1U << PB0);
    } else if (mode == VLV_EXH) {
        PORTB = (uint8_t)(1U << PB1);
    } else {
        PORTB = 0U;
    }
}

static void hw_init(void) {
    /* PB0 = SW_FILL, PB1 = SW_EXH */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/conversion) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    uint8_t vstate    = VLV_HOLD;
    uint8_t pulse_div = 0U;

    hw_init();

    for (;;) {
        uint16_t p_adc = adc_read(0U);
        uint16_t s_adc = adc_read(1U);

        int32_t err = (int32_t)s_adc - (int32_t)p_adc;
        int32_t aerr = (err < 0L) ? -err : err;

        /* State transition with hysteresis deadband */
        if (vstate == VLV_HOLD) {
            if (err > DEAD_EXIT) {
                vstate = VLV_FILL;
            } else if (err < -DEAD_EXIT) {
                vstate = VLV_EXH;
            }
        } else if (vstate == VLV_FILL) {
            if (err <= DEAD_ENTER) {
                vstate = VLV_HOLD;
            }
        } else { /* VLV_EXH */
            if (err >= -DEAD_ENTER) {
                vstate = VLV_HOLD;
            }
        }

        /* Drive continuously for coarse error; 1-in-3 pulse for soft landing */
        pulse_div = (uint8_t)((pulse_div + 1U) % 3U);
        if (vstate == VLV_HOLD) {
            set_valves(VLV_HOLD);
        } else if (aerr > COARSE_TH || pulse_div == 0U) {
            set_valves(vstate);
        } else {
            set_valves(VLV_HOLD);
        }
    }
}
