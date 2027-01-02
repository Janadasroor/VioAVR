#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Series-Resonant Half-Bridge Induction Heater (50 kHz)
 * with Current-Sense Frequency-Sweep Power Control
 * MCU: ATmega328P @ 16 MHz
 *
 * Half-bridge HS : PB1 (OC1A / do9), Timer1 Mode 8 Phase-Freq Correct PWM
 * Half-bridge LS : PB2 (OC1B / do10), complementary with 250 ns deadtime
 * Current sense  : PC0 (ADC0 / ch 16), CT + peak/envelope rectifier
 *
 * Tank resonance : L_coil = 40 uH, C_res = 250 nF -> f_r ~ 50.3 kHz
 * Control law    : Start at ~70 kHz (ICR1=114), sweep down toward ~55 kHz
 *                  (ICR1_MAX=152) until envelope ADC0 hits target.
 */

#define ICR1_MIN         114U    /* ~70.2 kHz (low power start) */
#define ICR1_MAX         152U    /* ~52.6 kHz (never below f_r ~ 50.3 kHz) */
#define DEADTIME_TICKS   4U      /* 250 ns @ 16 MHz per switching edge */

#define ADC_TARGET       320U    /* ~1.56 V envelope -> ~7.0 A_rms coil current */
#define ADC_HYST         5U

static void pwm_hb_set_icr(uint16_t icr)
{
    uint16_t half = icr >> 1;
    ICR1  = icr;
    OCR1A = (uint16_t)(half - DEADTIME_TICKS);
    OCR1B = (uint16_t)(half + DEADTIME_TICKS);
}

static void pwm_hb_init(uint16_t icr_init)
{
    /* PB1 (OC1A) and PB2 (OC1B) as outputs */
    DDRB |= (1U << DDB1) | (1U << DDB2);

    /*
     * Timer1 Mode 8: Phase & Frequency Correct PWM, TOP = ICR1 (WGM13=1)
     * OC1A non-inverting (COM1A1=1), OC1B inverting (COM1B1=1, COM1B0=1)
     * Prescaler = 1 (CS10=1) -> f = 16 MHz / (2 * ICR1)
     */
    TCCR1A = (1U << COM1A1) | (1U << COM1B1) | (1U << COM1B0);
    pwm_hb_set_icr(icr_init);
    TCNT1  = 0U;
    TCCR1B = (1U << WGM13) | (1U << CS10);
}

static void adc_init(void)
{
    /* AVcc reference (5.0V), channel ADC0 (PC0), prescaler 64 -> 250 kHz */
    ADMUX  = (1U << REFS0);
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS1);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

int main(void)
{
    uint16_t icr = ICR1_MIN;

    pwm_hb_init(icr);
    adc_init();

    /* Discard initial dummy conversion */
    (void)adc_read_ch0();

    for (;;) {
        uint16_t i_env = adc_read_ch0();

        if ((i_env < (uint16_t)(ADC_TARGET - ADC_HYST)) && (icr < ICR1_MAX)) {
            /* Sweep frequency DOWN toward resonance to raise heating power */
            icr++;
            pwm_hb_set_icr(icr);
        } else if ((i_env > (uint16_t)(ADC_TARGET + ADC_HYST)) && (icr > ICR1_MIN)) {
            /* Push frequency UP away from resonance to cap heating power */
            icr--;
            pwm_hb_set_icr(icr);
        }
    }

    return 0;
}
