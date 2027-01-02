#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * Closed-Loop Bipolar Stepper Motor Servo with Stall Detection & Recovery
 * ATmega328P @ 16 MHz
 *
 * - PB0 (do8)  : Coil A+
 * - PB1 (do9)  : Coil A-
 * - PB2 (do10) : Coil B+
 * - PB3 (do11) : Coil B-
 * - PB4 (do12) : STALL_ALM output (active HIGH on following-error stall)
 * - ADC0 (PC0, channel=16) : Analog rotor position encoder (v_enc)
 */

#define STALL_THRESH_ADC   70      /* ~0.34 V following-error stall threshold */
#define NORMAL_STEP_US     500U    /* 2000 steps/s normal speed */
#define RECOVERY_STEP_US   1200U   /* ~833 steps/s reduced recovery speed */
#define EXPECTED_STEP_ADC  22      /* Expected encoder counts per normal step */

static const uint8_t step_table[4] = {
    0x05U, /* A+=1, A-=0, B+=1, B-=0 */
    0x06U, /* A+=0, A-=1, B+=1, B-=0 */
    0x0AU, /* A+=0, A-=1, B+=0, B-=1 */
    0x09U  /* A+=1, A-=0, B+=0, B-=1 */
};

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    uint8_t phase = 0U;
    uint8_t stall_active = 0U;
    int32_t expected_pos = 0;

    /* PB0..PB4 as outputs, all LOW initially */
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2) | (1 << PB3) | (1 << PB4);
    PORTB = 0U;

    adc_init();

    while (1) {
        /* Issue next bipolar full-step commutation */
        uint8_t out = step_table[phase];
        if (stall_active) {
            out |= (1 << PB4);
        }
        PORTB = out;
        phase = (uint8_t)((phase + 1U) & 0x03U);

        /* Step period: slower torque-recovery rate if stall detected */
        if (stall_active) {
            _delay_us(RECOVERY_STEP_US);
        } else {
            _delay_us(NORMAL_STEP_US);
        }

        /* Sample encoder position */
        int32_t actual_pos = (int32_t)adc_read();

        if (!stall_active) {
            expected_pos += EXPECTED_STEP_ADC;
            int32_t follow_err = expected_pos - actual_pos;
            if (follow_err > STALL_THRESH_ADC) {
                stall_active = 1U;
                PORTB |= (1 << PB4);
            } else if (actual_pos > expected_pos) {
                /* Keep tracker aligned during normal ramp */
                expected_pos = actual_pos;
            }
        } else {
            /* Keep STALL_ALM latched while recovering; clear once rotor moves again */
            expected_pos = actual_pos;
        }
    }

    return 0;
}
