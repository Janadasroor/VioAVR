/*
 * Example 161: Inverter DC Arc Welder Constant-Current Droop & Anti-Stick Controller
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB1 (OC1A, do9): Timer1 Fast PWM Mode 14, TOP = ICR1 = 255 (62.5 kHz)
 *   PB0 (do8):       ANTISTICK indicator (HIGH when stuck-electrode detected)
 *
 * Inputs:
 *   PC0 (ADC0, channel = 16): V_arc / 12.0   (12 V -> 1.00 V, 6 V -> 0.50 V -> ADC = 102)
 *   PC1 (ADC1, channel = 17): I_sense = 0.8 V/A (3.0 A -> 2.40 V -> ADC = 492,
 *                                                1.0 A -> 0.80 V -> ADC = 164)
 *
 * Control:
 *   - Constant-current Q10 PI loop regulates welding current to 3.0 A in normal arc.
 *   - After startup blanking, if V_arc < 6.0 V for 8 consecutive samples, firmware
 *     declares a stuck electrode, asserts ANTISTICK on PB0, and throttles current
 *     target down to 1.0 A anti-stick safe level.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP             255u    /* 16 MHz / 256 = 62.5 kHz */
#define DUTY_MIN            2u
#define DUTY_MAX            180u
#define DUTY_INIT           64u     /* ~12 V / 48 V * 256 ~= 64 */

/* ADC targets (5.0 V AVcc reference, 10-bit ADC) */
#define ADC_I_NORMAL        492     /* 3.0 A * 0.8 V/A = 2.40 V -> 491.5 */
#define ADC_I_ANTISTICK     164     /* 1.0 A * 0.8 V/A = 0.80 V -> 163.8 */
#define ADC_V_STUCK_THRESH  102u    /* 6.0 V / 12 = 0.50 V -> 102.4 */

/* Debounce & startup blanking */
#define STARTUP_BLANK_CYCLES 30u    /* ~0.9 ms blanking before stuck-check */
#define STUCK_DEBOUNCE       8u

/* Q10 fixed-point CC PI gains */
#define KP_Q10              96
#define KI_Q10              24

#define INT_MIN_Q10         ((int32_t)DUTY_MIN * 1024L)
#define INT_MAX_Q10         ((int32_t)DUTY_MAX * 1024L)

static void timer1_weld_init(void)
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
    uint16_t blank_cnt = 0;
    uint8_t stuck_cnt = 0;
    uint8_t antistick = 0;

    adc_init();
    timer1_weld_init();

    for (;;) {
        uint16_t v_adc = adc_read_ch(0u);
        uint16_t i_adc = adc_read_ch(1u);

        /* Detect stuck electrode after startup blanking */
        if (blank_cnt < STARTUP_BLANK_CYCLES) {
            blank_cnt++;
        } else if (!antistick) {
            if (v_adc < ADC_V_STUCK_THRESH) {
                if (stuck_cnt < STUCK_DEBOUNCE) {
                    stuck_cnt++;
                }
                if (stuck_cnt >= STUCK_DEBOUNCE) {
                    antistick = 1;
                    PORTB |= (1 << PB0); /* assert ANTISTICK */
                    /* Immediately fold integrator down for fast current drop */
                    integ_q10 = 10L * 1024L;
                }
            } else {
                stuck_cnt = 0;
            }
        }

        int32_t target = antistick ? (int32_t)ADC_I_ANTISTICK : (int32_t)ADC_I_NORMAL;
        int32_t err = target - (int32_t)i_adc;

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

    return 0;
}
