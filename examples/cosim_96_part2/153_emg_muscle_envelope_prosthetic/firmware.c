/*
 * Example 153: Myoelectric EMG Prosthetic Hand Controller
 *              (Surface EMG Rectifier/Envelope -> Proportional Servo)
 * MCU: ATmega328P @ 16 MHz
 *
 * Input:
 *   PC0 (ADC0, channel = 16): v_env (rectified & RC-smoothed surface EMG envelope)
 *
 * Outputs:
 *   PB1 (OC1A, do9): Timer1 Fast PWM Mode 14 (10 kHz) -> filtered prosthetic grip (v_grip)
 *   PB0 (do8):       FLEX_ACTIVE indicator (HIGH during muscle contraction)
 *
 * Control:
 *   Baseline deadband suppresses resting EMG noise. Above deadband, proportional
 *   gain maps muscle envelope amplitude linearly to actuator PWM duty cycle.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         1599u   /* 16 MHz / 1600 = 10 kHz */

/* Baseline deadband & hysteresis (5.0 V AVcc ref, 10-bit ADC) */
#define ENV_DEADBAND    102u    /* ~0.50 V rest noise floor */
#define ENV_HYST        20u     /* ~0.10 V release hysteresis */
#define ENV_FULL_SCALE  520u    /* ~2.54 V peak contraction envelope */

static void timer1_grip_init(void)
{
    /* PB1 (OC1A, prosthetic actuator PWM) and PB0 (FLEX_ACTIVE) as outputs */
    DDRB |= (1 << PB1) | (1 << PB0);
    PORTB &= ~(1 << PB0);

    ICR1 = PWM_TOP;
    OCR1A = 0;
    TCNT1 = 0;

    /* Fast PWM Mode 14 (TOP = ICR1), non-inverting OC1A, prescaler = 1 */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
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

int main(void)
{
    uint8_t flex_active = 0;

    adc_init();
    timer1_grip_init();

    for (;;) {
        uint16_t env = adc_read_ch0();

        /* Hysteretic contraction detection */
        if (!flex_active && env >= ENV_DEADBAND) {
            flex_active = 1;
            PORTB |= (1 << PB0); /* assert FLEX_ACTIVE */
        } else if (flex_active && env < (ENV_DEADBAND - ENV_HYST)) {
            flex_active = 0;
            PORTB &= ~(1 << PB0); /* release */
        }

        if (env <= ENV_DEADBAND) {
            OCR1A = 0;
        } else {
            uint32_t span = (uint32_t)(ENV_FULL_SCALE - ENV_DEADBAND);
            uint32_t above = (uint32_t)(env - ENV_DEADBAND);
            uint32_t duty = (above * (uint32_t)PWM_TOP) / span;
            if (duty > (uint32_t)PWM_TOP) {
                duty = (uint32_t)PWM_TOP;
            }
            OCR1A = (uint16_t)duty;
        }
    }

    return 0;
}
