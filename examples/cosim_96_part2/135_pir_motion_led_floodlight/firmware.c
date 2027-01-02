/*
 * PIR Motion-Activated Soft-Fade LED Floodlight with Ambient Dusk Interlock
 * VioAVR + VioMATRIXC Co-Simulation Example 135 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 Mode 14 Fast PWM (ICR1 = 255, prescaler = 1 -> 62.5 kHz) on PB1 (OC1A / do9)
 *   - ADC0 (PC0, channel=16): PIR bandpass output centered at 2.5V (512 counts)
 *       Motion window trigger: |v_pir - 2.5V| > 0.8V (|adc - 512| > 164 counts)
 *   - ADC1 (PC1, channel=17): LDR dusk sensor (night when > ~2.93V / 600 counts)
 *   - Smooth soft-fade ramp up -> full-on hold -> soft-fade ramp down
 *   - PB0 (do8): ACTIVE indicator high while light is illuminated
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         255U    /* 16 MHz / 256 = 62.5 kHz Fast PWM */

#define PIR_MID_ADC     512     /* 2.50 V quiescent PIR bias */
#define PIR_TH_ADC      164     /* 0.80 V window threshold */
#define DUSK_TH_ADC     600U    /* ~2.93 V night interlock threshold */

#define RAMP_UP_STEP    4U      /* ~3.3 ms ramp 0 -> 100% @ ~52 us/loop */
#define RAMP_DN_STEP    5U      /* ~2.6 ms ramp 100% -> 0 @ ~52 us/loop */
#define HOLD_LOOPS      115U    /* ~6.0 ms hold timeout */

enum light_state {
    ST_IDLE = 0,
    ST_RAMP_UP,
    ST_HOLD,
    ST_RAMP_DOWN
};

static void hw_init(void) {
    /* PB0 (ACTIVE, do8) and PB1 (OC1A LED PWM, do9) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1 = 255, non-inverting OC1A, prescaler = 1 (62.5 kHz) */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));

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
    enum light_state state = ST_IDLE;
    uint16_t duty = 0U;
    uint16_t hold_cnt = 0U;

    hw_init();

    for (;;) {
        int16_t  pir_adc  = (int16_t)adc_read(0U);
        uint16_t dusk_adc = adc_read(1U);

        int16_t diff = (int16_t)(pir_adc - PIR_MID_ADC);
        if (diff < 0) {
            diff = -diff;
        }
        uint8_t motion = (diff > PIR_TH_ADC) && (dusk_adc > DUSK_TH_ADC);

        switch (state) {
            case ST_IDLE:
                duty = 0U;
                PORTB &= (uint8_t)~(1U << PB0);
                if (motion) {
                    state = ST_RAMP_UP;
                    PORTB |= (uint8_t)(1U << PB0);
                }
                break;

            case ST_RAMP_UP:
                duty += RAMP_UP_STEP;
                if (duty >= PWM_TOP) {
                    duty = PWM_TOP;
                    hold_cnt = HOLD_LOOPS;
                    state = ST_HOLD;
                }
                break;

            case ST_HOLD:
                duty = PWM_TOP;
                if (hold_cnt > 0U) {
                    hold_cnt--;
                } else {
                    state = ST_RAMP_DOWN;
                }
                break;

            case ST_RAMP_DOWN:
                if (duty > RAMP_DN_STEP) {
                    duty -= RAMP_DN_STEP;
                } else {
                    duty = 0U;
                    state = ST_IDLE;
                    PORTB &= (uint8_t)~(1U << PB0);
                }
                break;
        }

        OCR1A = duty;
    }

    return 0;
}
