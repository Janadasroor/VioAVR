/*
 * Example 27: Solar PV Panel Buck MPPT Controller (Perturb & Observe)
 * MCU: ATmega328P @ 16 MHz
 *
 * PWM Output:  PB1 (OC1A, do9), Timer1 Fast PWM mode 14 (TOP=ICR1=399 -> 40 kHz)
 * ADC Inputs:  PC0 (ADC0, ch16) = V_pv / 6.0  (17.5V -> 2.92V -> ADC ~= 597)
 *              PC1 (ADC1, ch17) = I_pv * 1.0  (2.2A  -> 2.20V -> ADC ~= 451)
 * Control:     Perturb & Observe (P&O) MPPT updated every 0.5 ms (20 PWM cycles)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP          399u   /* 16 MHz / (1 * (399 + 1)) = 40 kHz */
#define DUTY_MIN         80u    /* 20% duty clamp */
#define DUTY_MAX         368u   /* 92% duty clamp */
#define DUTY_INIT        220u   /* 55% initial duty (near Voc, climbs to MPP) */
#define DUTY_STEP        8u     /* 2% duty perturbation step */

#define PO_CYCLES        20u    /* 20 * 25 us = 0.5 ms P&O update interval */

static void timer1_pwm_init(void)
{
    DDRB |= (1u << PB1);

    /* Fast PWM mode 14: TOP = ICR1, non-inverting OC1A */
    TCCR1A = (1u << COM1A1) | (1u << WGM11);
    TCCR1B = (1u << WGM13) | (1u << WGM12) | (1u << CS10);

    ICR1 = PWM_TOP;
    OCR1A = DUTY_INIT;
    TIFR1 = (1u << TOV1);
}

static void adc_init(void)
{
    /* AVcc reference (5.0V), right-adjusted */
    ADMUX = (1u << REFS0);

    /* Enable ADC, prescaler 16 (1 MHz ADC clock -> ~13 us per conversion) */
    ADCSRA = (1u << ADEN) | (1u << ADPS2);
    ADCSRB = 0x00u;

    /* Disable digital input buffers on ADC0, ADC1 */
    DIDR0 = (1u << ADC0D) | (1u << ADC1D);
}

static uint16_t adc_read(uint8_t ch)
{
    ADMUX = (uint8_t)((1u << REFS0) | (ch & 0x0Fu));
    ADCSRA |= (1u << ADSC);
    while (ADCSRA & (1u << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static uint16_t clamp_duty(int16_t d)
{
    if (d < (int16_t)DUTY_MIN) {
        return DUTY_MIN;
    }
    if (d > (int16_t)DUTY_MAX) {
        return DUTY_MAX;
    }
    return (uint16_t)d;
}

int main(void)
{
    uint16_t duty = DUTY_INIT;
    uint16_t v_prev = 0u;
    uint32_t p_prev = 0u;
    uint8_t cycle_cnt = 0u;
    uint8_t first_sample = 1u;

    adc_init();
    timer1_pwm_init();

    for (;;) {
        /* Wait for one 40 kHz PWM period (25 us) */
        while (!(TIFR1 & (1u << TOV1))) {
            /* wait for timer overflow */
        }
        TIFR1 = (1u << TOV1);

        cycle_cnt++;
        if (cycle_cnt < PO_CYCLES) {
            continue;
        }
        cycle_cnt = 0u;

        /* Sample PV voltage (V_pv/6) and current (I_pv * 1V/A) */
        uint16_t v_now = adc_read(0u);
        uint16_t i_now = adc_read(1u);
        uint32_t p_now = (uint32_t)v_now * (uint32_t)i_now;

        if (first_sample) {
            first_sample = 0u;
            v_prev = v_now;
            p_prev = p_now;
            /* Initial step: increase duty to move left from Voc toward MPP */
            duty = clamp_duty((int16_t)duty + (int16_t)DUTY_STEP);
            OCR1A = duty;
            continue;
        }

        int32_t dp = (int32_t)p_now - (int32_t)p_prev;
        int16_t dv = (int16_t)v_now - (int16_t)v_prev;

        /* For a buck converter, increasing duty D lowers V_pv:
         *   dp > 0 && dv > 0  -> V_pv rose, P rose  -> raise V_pv (decrease D)
         *   dp > 0 && dv <= 0 -> V_pv fell, P rose  -> lower V_pv (increase D)
         *   dp <= 0 && dv > 0 -> V_pv rose, P fell  -> lower V_pv (increase D)
         *   dp <= 0 && dv <=0 -> V_pv fell, P fell  -> raise V_pv (decrease D)
         */
        int16_t step = 0;
        if (dp > 0) {
            step = (dv > 0) ? -(int16_t)DUTY_STEP : (int16_t)DUTY_STEP;
        } else {
            step = (dv > 0) ? (int16_t)DUTY_STEP : -(int16_t)DUTY_STEP;
        }

        duty = clamp_duty((int16_t)duty + step);
        OCR1A = duty;

        v_prev = v_now;
        p_prev = p_now;
    }

    return 0;
}
