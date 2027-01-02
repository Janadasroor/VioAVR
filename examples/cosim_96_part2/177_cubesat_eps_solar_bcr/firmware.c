/*
 * Example 177: CubeSat Electrical Power System (EPS)
 *              Solar Battery Charge Regulator & Eclipse Payload Shedding
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB1 (OC1A, do9): Timer1 Fast PWM Mode 14, TOP = ICR1 = 255 (62.5 kHz, SW_BCR)
 *   PB0 (do8):       SW_PAY    (Payload power switch: ON in sunlight, OFF in eclipse)
 *   PB2 (do10):      SAFE_MODE (HIGH when payload shed to preserve avionics)
 *
 * Inputs:
 *   PC0 (ADC0, channel = 16): V_bus / 3.0 (8.4 V -> 2.80 V -> ADC = 573,
 *                                          7.4 V -> 2.47 V -> ADC = 505)
 *   PC1 (ADC1, channel = 17): V_pv  / 4.0 (16.0 V -> 4.00 V -> ADC = 819)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP             255u    /* 16 MHz / 256 = 62.5 kHz */
#define DUTY_MIN            8u
#define DUTY_MAX            235u
#define DUTY_INIT           138u    /* ~8.4 V / 16 V * 256 ~= 134 */

/* ADC thresholds (5.0 V AVcc reference, 10-bit ADC) */
#define ADC_BUS_TARGET      573     /* 8.40 V / 3 = 2.80 V -> 573.4 */
#define ADC_BUS_SHED        505u    /* 7.40 V / 3 = 2.467 V -> 505.2 */
#define ADC_PV_ECLIPSE      205u    /* 4.00 V / 4 = 1.00 V -> 204.8 */

/* Q10 fixed-point BCR PI gains */
#define KP_Q10              240
#define KI_Q10              64

#define INT_MIN_Q10         ((int32_t)DUTY_MIN * 1024L)
#define INT_MAX_Q10         ((int32_t)DUTY_MAX * 1024L)

static void timer1_bcr_init(void)
{
    DDRB |= (1 << PB1) | (1 << PB0) | (1 << PB2);
    /* Start in sunlight mode: payload ON, SAFE_MODE OFF */
    PORTB = (uint8_t)((PORTB | (1 << PB0)) & ~(1 << PB2));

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
    DIDR0 = (1 << ADC0D) | (1 << ADC1D);
}

static uint16_t adc_read_ch(uint8_t ch)
{
    ADMUX = (uint8_t)((1 << REFS0) | (ch & 0x07u));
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
    uint8_t safe_mode = 0;
    uint8_t shed_cnt = 0;
    uint16_t blank_cnt = 0;

    adc_init();
    timer1_bcr_init();

    for (;;) {
        uint16_t vbus_adc = adc_read_ch(0u);
        uint16_t vpv_adc  = adc_read_ch(1u);

        /* After brief startup blanking, monitor for eclipse droop (<7.4 V) */
        if (blank_cnt < 40u) {
            blank_cnt++;
        } else if (!safe_mode) {
            if (vbus_adc < ADC_BUS_SHED && vpv_adc < ADC_PV_ECLIPSE) {
                if (shed_cnt < 6u) {
                    shed_cnt++;
                }
                if (shed_cnt >= 6u) {
                    safe_mode = 1;
                    /* Shed non-critical payload & assert SAFE_MODE */
                    PORTB = (uint8_t)((PORTB & ~(1 << PB0)) | (1 << PB2));
                }
            } else {
                shed_cnt = 0;
            }
        }

        if (safe_mode) {
            OCR1A = 0;
            integ_q10 = 0;
        } else {
            int32_t err = (int32_t)ADC_BUS_TARGET - (int32_t)vbus_adc;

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
        }
    }

    return 0;
}
