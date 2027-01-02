#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * CubeSat B-Dot Detumbling Magnetorquer H-Bridge Dipole Current Controller
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 255): 62.5 kHz 5 V H-bridge PWM
 *     PB1 (OC1A / do9)  : DIR_P (positive coil dipole current)
 *     PB2 (OC1B / do10) : DIR_N (negative coil dipole current)
 * - ADC0 (PC0, channel=16 via avr_adc_bridge): magnetometer B-dot rate v_bdot
 *     Centered at 2.50 V (512 counts): +1.2 V -> 3.7 V, -1.2 V -> 1.3 V
 * - B-dot detumbling control law: I_coil = -k * dB/dt
 */

#define PWM_TOP     255U
#define CENTER_ADC  512
#define K_BDOT_Q8   200     /* ~0.78 PWM counts per ADC LSB -> ~75% duty @ +/-1.2 V */

static void pwm_init(void) {
    DDRB |= (1 << PB1) | (1 << PB2);
    ICR1 = PWM_TOP;
    OCR1A = 0;
    OCR1B = 0;
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/sample) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

int main(void) {
    pwm_init();
    adc_init();

    while (1) {
        int32_t bdot_err = (int32_t)adc_read() - CENTER_ADC;
        /* B-dot detumbling law: drive opposite polarity to dB/dt */
        int32_t u = -(K_BDOT_Q8 * bdot_err) / 256;

        if (u > (int32_t)PWM_TOP) {
            u = (int32_t)PWM_TOP;
        } else if (u < -(int32_t)PWM_TOP) {
            u = -(int32_t)PWM_TOP;
        }

        if (u >= 0) {
            OCR1A = (uint16_t)u;
            OCR1B = 0;
        } else {
            OCR1A = 0;
            OCR1B = (uint16_t)(-u);
        }
    }

    return 0;
}
