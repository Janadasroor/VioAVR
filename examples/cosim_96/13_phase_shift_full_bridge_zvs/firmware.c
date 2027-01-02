/*
 * Example 13: 48V -> 12V Phase-Shifted Full-Bridge (PSFB) ZVS DC-DC Converter
 * MCU: ATmega328P @ 16 MHz
 *
 * Timer1 CTC Mode 12 (TOP = ICR1 = 159 -> 10 us half-period -> 50 kHz toggle):
 *   Leading leg:  PB1 (OC1A, do9)  toggles at TCNT1 == 0
 *   Lagging leg:  PB2 (OC1B, do10) toggles at TCNT1 == OCR1B (phase overlap)
 *   Phase shift overlap duty = OCR1B / 160 (clamped to [20, 144] -> 12.5%..90%)
 *
 * Feedback:
 *   PC0 (ADC0, channel=16): Vfb = Vout / 4.0
 *   Target Vout = 12.0V -> Vfb = 3.00V -> ADC ~= 614 (5.0V AVcc ref)
 *
 * Control:
 *   Soft-start ramp + fixed-point PI regulator with conditional anti-windup
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define HALF_PERIOD_TOP  159u   /* 16 MHz / (2 * 1 * (159 + 1)) = 50 kHz */
#define PHASE_MIN        40u    /* OCR1B = 120 (~5V) */
#define PHASE_MAX        120u   /* OCR1B = 40  (~16.6V) */
#define PHASE_INIT       88u    /* OCR1B = 72..88 (~12V nominal operating point) */

/* Target feedback: 12.0V / 4 = 3.00V -> 3.00 / 5.00 * 1024 = 614.4 -> 614 */
#define ADC_TARGET       614

/* PI gains in Q10 fixed-point (scaled by 1024) */
#define KP_Q10           16     /* damped proportional gain */
#define KI_Q10           4      /* integral gain for fast settling to 12.0V */

#define INT_MIN_Q10      ((int32_t)PHASE_MIN * 1024L)
#define INT_MAX_Q10      ((int32_t)PHASE_MAX * 1024L)

static void timer1_psfb_init(void)
{
    /* PB1 (OC1A, leading leg) and PB2 (OC1B, lagging leg) as outputs */
    DDRB |= (1 << PB1) | (1 << PB2);

    /* Ensure deterministic initial phase relationship before starting clock */
    PORTB &= ~((1 << PB1) | (1 << PB2));

    /* CTC mode 12: WGM13:0 = 1100 (TOP = ICR1), Toggle OC1A and OC1B on compare match */
    TCCR1A = (1 << COM1A0) | (1 << COM1B0);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10); /* prescaler = 1 */

    ICR1 = HALF_PERIOD_TOP;
    OCR1A = 1;
    OCR1B = PHASE_INIT;
    TCNT1 = 0;
    TIFR1 = (1 << ICF1);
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

static uint16_t clamp_phase(int32_t val)
{
    if (val < (int32_t)PHASE_MIN) {
        return PHASE_MIN;
    }
    if (val > (int32_t)PHASE_MAX) {
        return PHASE_MAX;
    }
    return (uint16_t)val;
}

int main(void)
{
    int32_t integrator_q10 = (int32_t)PHASE_INIT * 1024L;
    int32_t soft_target = 500;
    uint16_t next_phase = PHASE_INIT;

    adc_init();
    timer1_psfb_init();

    for (;;) {
        /* Synchronize to end of half-period (TCNT1 wraps at ICR1 = 159 -> 0) */
        while (!(TIFR1 & (1 << ICF1))) {
            /* wait for wrap */
        }
        TIFR1 = (1 << ICF1);

        /* Write pipelined phase IMMEDIATELY at TCNT1 ~ 5..12 (< PHASE_MIN=40)
         * so OC1B never misses a toggle and higher phase increases Vout. */
        OCR1B = next_phase;

        /* Sample Vout/4 (~13 us at 1 MHz ADC clock) */
        uint16_t adc_val = adc_read_ch0();

        /* Soft-start ramp from 500 to 614 */
        if (soft_target < ADC_TARGET) {
            soft_target += 4;
            if (soft_target > ADC_TARGET) {
                soft_target = ADC_TARGET;
            }
        }

        int32_t err = soft_target - (int32_t)adc_val;

        int32_t next_int_q10 = integrator_q10 + (int32_t)KI_Q10 * err;
        if (next_int_q10 > INT_MAX_Q10) {
            next_int_q10 = INT_MAX_Q10;
        } else if (next_int_q10 < INT_MIN_Q10) {
            next_int_q10 = INT_MIN_Q10;
        }

        int32_t u_q10 = ((int32_t)KP_Q10 * err) + next_int_q10;
        uint16_t phase = clamp_phase(u_q10 >> 10);

        if (!((phase == PHASE_MAX && err > 0) || (phase == PHASE_MIN && err < 0))) {
            integrator_q10 = next_int_q10;
        }

        next_phase = phase;
    }

    return 0;
}
