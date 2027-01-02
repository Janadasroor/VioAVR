/*
 * Example 185: Qi Wireless Power Receiver
 *              (100 kHz Coupled Coil + Closed-Loop 5.0 V Buck Post-Regulator)
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB1 (OC1A, do9): Timer1 Fast PWM Mode 14, TOP = ICR1 = 255 (62.5 kHz)
 *   PB0 (do8):       QI_CHG_OK indicator (HIGH when Vout regulated near 5.0 V)
 *
 * Input:
 *   PC0 (ADC0, channel = 16): Vout / 2.0 (5.00 V -> 2.50 V -> ADC = 512)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         255u    /* 16 MHz / 256 = 62.5 kHz */
#define DUTY_MIN        10u
#define DUTY_MAX        230u
#define DUTY_INIT       140u    /* ~5 V / 9 V * 256 ~= 142 */

/* Target: 5.00 V / 2 = 2.50 V -> 512 counts (5.0 V AVcc ref) */
#define ADC_TARGET      512
#define ADC_OK_LOW      486u    /* 4.75 V */
#define ADC_OK_HIGH     538u    /* 5.25 V */
#define OK_DEBOUNCE     8u

/* Q10 fixed-point PI gains */
#define KP_Q10          100
#define KI_Q10          24

#define INT_MIN_Q10     ((int32_t)DUTY_MIN * 1024L)
#define INT_MAX_Q10     ((int32_t)DUTY_MAX * 1024L)

static void timer1_buck_init(void)
{
    DDRB |= (1 << PB1) | (1 << PB0);
    PORTB &= ~(1 << PB0);

    ICR1 = PWM_TOP;
    OCR1A = DUTY_INIT;
    TCNT1 = 0;

    /* Fast PWM Mode 14 (TOP = ICR1), non-inverting OC1A, prescaler = 1 */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void)
{
    ADMUX = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2); /* 1 MHz ADC clock (~13 us/conv) */
    ADCSRB = 0;
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait */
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

int main(void)
{
    int32_t integ_q10 = (int32_t)DUTY_INIT * 1024L;
    uint8_t ok_cnt = 0;

    adc_init();
    timer1_buck_init();

    for (;;) {
        uint16_t v_adc = adc_read_ch0();
        int32_t err = (int32_t)ADC_TARGET - (int32_t)v_adc;

        int32_t next_int = integ_q10 + ((int32_t)KI_Q10 * err);
        if (next_int > INT_MAX_Q10) {
            next_int = INT_MAX_Q10;
        } else if (next_int < INT_MIN_Q10) {
            next_int = INT_MIN_Q10;
        }

        int32_t u_q10 = ((int32_t)KP_Q10 * err) + next_int;
        uint16_t duty = clamp_duty(u_q10 >> 10);

        if (!((duty == DUTY_MAX && err > 0) || (duty == DUTY_MIN && err < 0))) {
            integ_q10 = next_int;
        }

        OCR1A = duty;

        /* QI_CHG_OK indicator when output regulated within 4.75..5.25 V */
        if (v_adc >= ADC_OK_LOW && v_adc <= ADC_OK_HIGH) {
            if (ok_cnt < OK_DEBOUNCE) {
                ok_cnt++;
            }
            if (ok_cnt >= OK_DEBOUNCE) {
                PORTB |= (1 << PB0);
            }
        } else {
            ok_cnt = 0;
            PORTB &= ~(1 << PB0);
        }
    }

    return 0;
}
