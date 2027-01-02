#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Dual-Rail OLED Display Bias Supply Controller (ATmega328P @ 16 MHz)
 *
 * - Timer1 Fast PWM 8-bit Mode 5 (62.5 kHz @ 16 MHz)
 *   - PB1 (OC1A / do9):  +12.0V ELVDD boost stage
 *   - PB2 (OC1B / do10):  -5.0V ELVSS inverting buck-boost stage
 * - ADC0 (PC0 / ch16): ELVDD / 4 divider (+12.0V -> 3.00V -> ADC 614)
 * - ADC1 (PC1 / ch17): Level-shifted ELVSS (2.5 + 0.3*V_elvss; -5.0V -> 1.00V -> ADC 205)
 * - Dual independent fixed-point PI controllers with anti-windup clamping
 */

#define MAX_DUTY            200U    /* 78% max duty cycle */
#define MIN_DUTY            0U

#define TARGET_ELVDD_ADC    614L    /* +12.0V / 4 = 3.00V @ 5.0V AVcc */
#define TARGET_ELVSS_ADC    205L    /* 2.5 + 0.3 * (-5.0) = 1.00V @ 5.0V AVcc */

#define PI_SCALE            64L
#define INT_MAX_SUM         ((int32_t)MAX_DUTY * PI_SCALE)
#define INT_MIN_SUM         0L

static void pwm_init(void) {
    /* Configure PB1 (OC1A) and PB2 (OC1B) as outputs */
    DDRB |= (1 << PB1) | (1 << PB2);

    /* Fast PWM 8-bit (Mode 5: WGM12=1, WGM10=1), non-inverting OC1A & OC1B, prescaler 1 */
    OCR1A = 0U;
    OCR1B = 0U;
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << WGM10);
    TCCR1B = (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    /* AVcc reference (5.0V) */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);

    /* Disable digital input buffers on ADC0 and ADC1 */
    DIDR0 = (1 << ADC0D) | (1 << ADC1D);
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1 << REFS0) | (ch & 0x07U));
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static uint8_t pi_update(int32_t err, int32_t *integrator) {
    int32_t next_int = *integrator + err;
    if (next_int > INT_MAX_SUM) {
        next_int = INT_MAX_SUM;
    } else if (next_int < INT_MIN_SUM) {
        next_int = INT_MIN_SUM;
    }
    *integrator = next_int;

    int32_t duty = (err / 16L) + (next_int / PI_SCALE);
    if (duty > (int32_t)MAX_DUTY) {
        duty = (int32_t)MAX_DUTY;
    } else if (duty < (int32_t)MIN_DUTY) {
        duty = (int32_t)MIN_DUTY;
    }
    return (uint8_t)duty;
}

int main(void) {
    int32_t int_elvdd = 0;
    int32_t int_elvss = 0;

    pwm_init();
    adc_init();

    while (1) {
        int32_t fb_elvdd = (int32_t)adc_read(0U);
        int32_t fb_elvss = (int32_t)adc_read(1U);

        /* ELVDD (+12V): positive error when fb < target */
        int32_t err_elvdd = TARGET_ELVDD_ADC - fb_elvdd;
        OCR1A = pi_update(err_elvdd, &int_elvdd);

        /* ELVSS (-5V): level-shifted voltage drops as rail goes more negative */
        int32_t err_elvss = fb_elvss - TARGET_ELVSS_ADC;
        OCR1B = pi_update(err_elvss, &int_elvss);
    }

    return 0;
}
