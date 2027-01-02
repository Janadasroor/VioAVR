/*
 * Example 97: LLC Resonant Half-Bridge DC-DC Converter (48V -> 12V)
 *             with Variable-Frequency PFM Regulation
 * MCU: ATmega328P @ 16 MHz
 *
 * Timer1 Phase-Correct PWM Mode 10 (TOP = ICR1, prescaler = 1):
 *   f_sw = F_CPU / (2 * ICR1)
 *   Resonant tank: Lr = 15 uH, Cr = 47 nF, Lm = 60 uH -> fr ~= 189.6 kHz, fm ~= 84.8 kHz
 *
 *   Complementary outputs with hardware dead-time (dual compare):
 *     PB1 (OC1A, do9)  = High-Side gate (SW_HS), non-inverting (COM1A1:0 = 10)
 *     PB2 (OC1B, do10) = Low-Side gate  (SW_LS), inverting     (COM1B1:0 = 11)
 *     OCR1A = (ICR1 / 2) - DEAD_TIME_TICKS
 *     OCR1B = (ICR1 / 2) + DEAD_TIME_TICKS
 *     Dead-time = 2 * DEAD_TIME_TICKS * 62.5 ns = 250 ns (DEAD_TIME_TICKS = 2)
 *
 * PFM Regulation (inductive region above fm):
 *   Decreasing f_sw (increasing ICR1) raises LLC resonant gain -> raises Vout.
 *   Increasing f_sw (decreasing ICR1) lowers LLC resonant gain -> lowers Vout.
 *
 * Feedback:
 *   PC0 (ADC0, channel = 16): Vfb = Vout / 4.0
 *   Target Vout = 12.0V -> Vfb = 3.00V -> ADC ~= 614 (5.0V AVcc ref)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/* Switching frequency limits via ICR1 (f_sw = 16 MHz / (2 * ICR1)):
 *   ICR1_MIN = 36 -> 222.2 kHz (above fr, lower gain)
 *   ICR1_MAX = 80 -> 100.0 kHz (below fr, higher gain)
 *   ICR1_INIT = 52 -> 153.8 kHz (soft-start above nominal)
 */
#define ICR1_MIN         36u
#define ICR1_MAX         80u
#define ICR1_INIT        52u
#define DEAD_TIME_TICKS  2u    /* 2 * 2 / 16 MHz = 250 ns dead-time */

/* Target feedback: 12.0V / 4 = 3.00V -> 3.00 / 5.00 * 1024 = 614 */
#define ADC_TARGET       614

/* PI controller gains in Q10 fixed-point (scaled by 1024) */
#define KP_Q10           40
#define KI_Q10           6

#define INT_MIN_Q10      ((int32_t)ICR1_MIN * 1024L)
#define INT_MAX_Q10      ((int32_t)ICR1_MAX * 1024L)

static void timer1_llc_pfm_init(void)
{
    /* PB1 (OC1A, SW_HS) and PB2 (OC1B, SW_LS) as outputs */
    DDRB |= (1 << PB1) | (1 << PB2);
    PORTB &= ~((1 << PB1) | (1 << PB2));

    uint16_t half = ICR1_INIT >> 1;
    ICR1  = ICR1_INIT;
    OCR1A = half - DEAD_TIME_TICKS;
    OCR1B = half + DEAD_TIME_TICKS;
    TCNT1 = 0;

    /* Mode 10: Phase-Correct PWM, TOP = ICR1
     * COM1A1:0 = 10 (non-inverting), COM1B1:0 = 11 (inverting) */
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << COM1B0) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << CS10); /* prescaler = 1 */
}

static void timer1_set_period(uint16_t top)
{
    uint16_t half = top >> 1;
    ICR1  = top;
    OCR1A = half - DEAD_TIME_TICKS;
    OCR1B = half + DEAD_TIME_TICKS;
}

static void adc_init(void)
{
    /* AVcc reference (REFS0=1), right-adjusted, channel 0 (PC0/ADC0) */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 16 (1 MHz ADC clock -> ~13 us per conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2);
    ADCSRB = 0;

    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static uint16_t clamp_icr1(int32_t val)
{
    if (val < (int32_t)ICR1_MIN) {
        return ICR1_MIN;
    }
    if (val > (int32_t)ICR1_MAX) {
        return ICR1_MAX;
    }
    return (uint16_t)val;
}

int main(void)
{
    int32_t integrator_q10 = (int32_t)ICR1_INIT * 1024L;
    int32_t soft_target = 480;

    adc_init();
    timer1_llc_pfm_init();

    for (;;) {
        uint16_t adc_val = adc_read_ch0();

        /* Soft-start ramp to 12.0V target */
        if (soft_target < ADC_TARGET) {
            soft_target += 2;
            if (soft_target > ADC_TARGET) {
                soft_target = ADC_TARGET;
            }
        }

        /* Positive error (Vout < target) -> increase ICR1 (lower f_sw -> higher LLC gain) */
        int32_t err = soft_target - (int32_t)adc_val;

        int32_t next_int_q10 = integrator_q10 + (int32_t)KI_Q10 * err;
        if (next_int_q10 > INT_MAX_Q10) {
            next_int_q10 = INT_MAX_Q10;
        } else if (next_int_q10 < INT_MIN_Q10) {
            next_int_q10 = INT_MIN_Q10;
        }

        int32_t u_q10 = ((int32_t)KP_Q10 * err) + next_int_q10;
        uint16_t new_top = clamp_icr1(u_q10 >> 10);

        /* Conditional anti-windup */
        if (!((new_top == ICR1_MAX && err > 0) || (new_top == ICR1_MIN && err < 0))) {
            integrator_q10 = next_int_q10;
        }

        timer1_set_period(new_top);
    }

    return 0;
}
