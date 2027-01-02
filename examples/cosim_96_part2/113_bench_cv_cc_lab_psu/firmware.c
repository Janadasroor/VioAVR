/*
 * Example 113: Programmable Bench Lab Power Supply
 *              (12.0 V CV / 1.0 A CC Auto-Crossover)
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB1 (OC1A, do9): Timer1 Fast PWM Mode 14, TOP = ICR1 = 255 (62.5 kHz)
 *   PB0 (do8):       CC_MODE indicator (HIGH when current-limiting)
 *
 * Inputs:
 *   PC0 (ADC0, channel = 16): Vfb = Vout / 4.0  (12.0 V -> 3.00 V -> ADC = 614)
 *   PC1 (ADC1, channel = 17): Isense = 2.5 V/A  (1.00 A -> 2.50 V -> ADC = 512)
 *
 * Control:
 *   Dual CV / CC fixed-point Q10 PI loops with minimum-duty selection:
 *     duty = min(duty_cv, duty_cc)
 *   Anti-windup tracking prevents the inactive loop from saturating.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         255u    /* 16 MHz / 256 = 62.5 kHz */
#define DUTY_MIN        10u
#define DUTY_MAX        240u
#define DUTY_INIT       150u    /* ~12V / 20V * 256 ~= 154 */

/* Setpoints (5.0 V AVcc reference, 10-bit ADC) */
#define ADC_CV_TARGET   614     /* 12.0 V / 4 = 3.00 V -> 614.4 */
#define ADC_CC_TARGET   512     /* 1.0 A * 2.5 V/A = 2.50 V -> 512 */

/* Q10 fixed-point PI gains */
#define CV_KP_Q10       400
#define CV_KI_Q10       120
#define CC_KP_Q10       80
#define CC_KI_Q10       24

#define INT_MIN_Q10     ((int32_t)DUTY_MIN * 1024L)
#define INT_MAX_Q10     ((int32_t)DUTY_MAX * 1024L)

static void timer1_buck_init(void)
{
    /* PB1 (OC1A, buck PWM) and PB0 (CC_MODE LED) as outputs */
    DDRB |= (1 << PB1) | (1 << PB0);
    PORTB &= ~(1 << PB0);

    ICR1 = PWM_TOP;
    OCR1A = DUTY_INIT;
    TCNT1 = 0;

    /* Fast PWM Mode 14 (TOP = ICR1), non-inverting OC1A, prescaler = 1 */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
    TIFR1 = (1 << TOV1);
}

static void adc_init(void)
{
    /* AVcc reference (REFS0=1), right-adjusted */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 16 (1 MHz ADC clock -> ~13 us per conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2);
    ADCSRB = 0;

    /* Disable digital input buffers on ADC0 and ADC1 */
    DIDR0 = (1 << ADC0D) | (1 << ADC1D);
}

static uint16_t adc_read_ch(uint8_t ch)
{
    ADMUX = (uint8_t)((1 << REFS0) | (ch & 0x07u));
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static uint16_t clamp_duty(int32_t val)
{
    if (val < (int32_t)DUTY_MIN) {
        return DUTY_MIN;
    }
    if (val > (int32_t)DUTY_MAX) {
        return DUTY_MAX;
    }
    return (uint16_t)val;
}

static int32_t clamp_int(int32_t val)
{
    if (val < INT_MIN_Q10) {
        return INT_MIN_Q10;
    }
    if (val > INT_MAX_Q10) {
        return INT_MAX_Q10;
    }
    return val;
}

int main(void)
{
    int32_t cv_int_q10 = (int32_t)DUTY_INIT * 1024L;
    int32_t cc_int_q10 = (int32_t)DUTY_MAX * 1024L;

    adc_init();
    timer1_buck_init();

    for (;;) {
        uint16_t v_adc = adc_read_ch(0u);
        uint16_t i_adc = adc_read_ch(1u);

        int32_t err_cv = (int32_t)ADC_CV_TARGET - (int32_t)v_adc;
        int32_t err_cc = (int32_t)ADC_CC_TARGET - (int32_t)i_adc;

        /* CV PI loop */
        int32_t next_cv_int = clamp_int(cv_int_q10 + ((int32_t)CV_KI_Q10 * err_cv));
        int32_t u_cv = ((int32_t)CV_KP_Q10 * err_cv) + next_cv_int;
        uint16_t duty_cv = clamp_duty(u_cv >> 10);

        /* CC PI loop */
        int32_t next_cc_int = clamp_int(cc_int_q10 + ((int32_t)CC_KI_Q10 * err_cc));
        int32_t u_cc = ((int32_t)CC_KP_Q10 * err_cc) + next_cc_int;
        uint16_t duty_cc = clamp_duty(u_cc >> 10);

        /* Minimum-duty selector for seamless CV/CC auto-crossover */
        if (duty_cc < duty_cv) {
            OCR1A = duty_cc;
            PORTB |= (1 << PB0); /* CC_MODE asserted */

            if (!((duty_cc == DUTY_MAX && err_cc > 0) || (duty_cc == DUTY_MIN && err_cc < 0))) {
                cc_int_q10 = next_cc_int;
            }
            /* Track-clamp inactive CV integrator so return to CV is clean */
            int32_t track_max = ((int32_t)duty_cc + 16L) * 1024L;
            cv_int_q10 = (next_cv_int > track_max) ? track_max : next_cv_int;
        } else {
            OCR1A = duty_cv;
            PORTB &= ~(1 << PB0); /* CV mode */

            if (!((duty_cv == DUTY_MAX && err_cv > 0) || (duty_cv == DUTY_MIN && err_cv < 0))) {
                cv_int_q10 = next_cv_int;
            }
            /* Track-clamp inactive CC integrator so transition to CC is fast */
            int32_t track_max = ((int32_t)duty_cv + 16L) * 1024L;
            cc_int_q10 = (next_cc_int > track_max) ? track_max : next_cc_int;
        }
    }

    return 0;
}
