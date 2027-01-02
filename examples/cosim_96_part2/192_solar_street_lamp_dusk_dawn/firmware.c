/*
 * Autonomous Solar Street Lamp (Dusk-to-Dawn Photocell + Two-Stage Dimming CC LED Driver)
 * VioAVR + VioMATRIXC Co-Simulation Example 192 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 Mode 10 (phase-correct PWM, TOP = ICR1 = 128, prescaler = 1 -> 62.500 kHz)
 *     on PB1 (OC1A/do9) driving high-side buck switch for constant-current LED string
 *   - LED current sense (R_shunt = 1.0 ohm -> 1.0 V/A) on ADC0 (PC0, channel=16)
 *   - Photocell daylight sensor on ADC1 (PC1, channel=17):
 *       Daylight (>= 1.5 V, ADC >= 307): Lamp OFF (0.0 A)
 *       Night    (<  1.5 V, ADC <  307): Constant-current PI regulation active
 *   - Motion sensor input on PD2 (di26):
 *       HIGH (4..10 ms):  Full-bright 1.0 A (205 ADC counts)
 *       LOW  (10..16 ms): Eco-dim     0.4 A (82 ADC counts)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP       128U   /* 16 MHz / (2 * 128) = 62.500 kHz phase-correct PWM */
#define MIN_DUTY      0U
#define MAX_DUTY      115U   /* ~90% maximum duty clamp */

#define DAY_ADC_TH    307U   /* 1.50 V dusk/dawn threshold */
#define IREF_FULL     205L   /* 1.00 A @ 1.0 ohm shunt (AVcc = 5.0 V) */
#define IREF_ECO      82L    /* 0.40 A @ 1.0 ohm shunt (AVcc = 5.0 V) */

/* Q10 fixed-point PI gains for buck constant-current LED loop */
#define PI_SCALE      1024L
#define PI_SHIFT      10
#define KP_GAIN       256L
#define KI_GAIN       32L
#define INTEG_MIN     0L
#define INTEG_MAX     ((int32_t)MAX_DUTY * PI_SCALE)

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static void hw_init(void) {
    /* PB1 (OC1A) = buck switch gate drive */
    DDRB  = (uint8_t)(1U << PB1);
    PORTB = 0U;

    /* PD2 (di26) = motion sensor input */
    DDRD &= (uint8_t)~(1U << PD2);

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1 = 128), prescaler = 1 -> 62.5 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 0U;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS10));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/conversion) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    int32_t pi_integ = 0L;
    hw_init();

    for (;;) {
        uint16_t i_adc   = adc_read(0U);
        uint16_t day_adc = adc_read(1U);

        /* Daylight: shut down LED driver cleanly */
        if (day_adc >= DAY_ADC_TH) {
            pi_integ = 0L;
            OCR1A    = 0U;
            continue;
        }

        /* Night: select target LED current from motion sensor (PD2/di26) */
        uint8_t motion = (PIND & (uint8_t)(1U << PD2)) ? 1U : 0U;
        int32_t i_ref  = motion ? IREF_FULL : IREF_ECO;
        int32_t err    = i_ref - (int32_t)i_adc;

        /* PI constant-current regulation with conditional-integration anti-windup */
        int32_t p_term    = err * KP_GAIN;
        int32_t new_integ = pi_integ + (err * KI_GAIN);
        if (new_integ < INTEG_MIN) {
            new_integ = INTEG_MIN;
        } else if (new_integ > INTEG_MAX) {
            new_integ = INTEG_MAX;
        }

        int32_t u_q  = p_term + new_integ;
        int32_t duty = u_q >> PI_SHIFT;

        uint8_t sat_high = (duty > (int32_t)MAX_DUTY) && (err > 0);
        uint8_t sat_low  = (duty < (int32_t)MIN_DUTY) && (err < 0);
        if (!sat_high && !sat_low) {
            pi_integ = new_integ;
        }

        if (duty < (int32_t)MIN_DUTY) {
            duty = (int32_t)MIN_DUTY;
        } else if (duty > (int32_t)MAX_DUTY) {
            duty = (int32_t)MAX_DUTY;
        }

        OCR1A = (uint16_t)duty;
    }
}
