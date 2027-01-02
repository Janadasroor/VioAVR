/*
 * 48V -> 12V Telecom Forward Converter Controller (ATmega328P @ 16 MHz)
 *
 * - Timer1 Fast PWM (Mode 14, TOP=ICR1=319) on PB1 (OC1A) at 50 kHz
 * - ADC0 (PC0) samples Vout/4 via 30k/10k divider (12.0V -> 3.0V -> 614 counts)
 * - Soft-start ramp + fixed-point PI controller with anti-windup
 * - Strict <45% duty-cycle clamp (OCR1A <= 142 -> 44.375%) for 1:1 reset winding
 *   flux balance
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP         319U     /* 16 MHz / (1 * (319 + 1)) = 50 kHz */
#define DUTY_MAX        142U     /* 142 / 320 = 44.375% (< 45% clamp) */
#define DUTY_MIN        0U

#define VREF_TARGET_ADC 614      /* (12.0V / 4) / 5.0V * 1023 ~= 614 */
#define SS_STEP_COUNTS  32       /* Soft-start ramp step per ADC sample */

/* Fixed-point PI gains (scaled by 1/16) */
#define KP_GAIN         4L
#define KI_GAIN         1L
#define PI_SHIFT        4

#define INTEG_MAX       ((int32_t)DUTY_MAX << PI_SHIFT)
#define INTEG_MIN       0L

static volatile int16_t setpoint_adc = 0;
static volatile int32_t integ_acc = 0;

ISR(ADC_vect)
{
    int16_t adc_val = (int16_t)ADC;

    /* Soft-start ramp */
    if (setpoint_adc < VREF_TARGET_ADC) {
        int16_t next_sp = setpoint_adc + SS_STEP_COUNTS;
        if (next_sp > VREF_TARGET_ADC) {
            next_sp = VREF_TARGET_ADC;
        }
        setpoint_adc = next_sp;
    }

    int16_t err = setpoint_adc - adc_val;

    /* Update integrator with anti-windup clamping */
    int32_t next_integ = integ_acc + (KI_GAIN * (int32_t)err);
    if (next_integ > INTEG_MAX) {
        next_integ = INTEG_MAX;
    } else if (next_integ < INTEG_MIN) {
        next_integ = INTEG_MIN;
    }
    integ_acc = next_integ;

    /* PI output */
    int32_t ctrl = ((KP_GAIN * (int32_t)err) + integ_acc) >> PI_SHIFT;

    /* Strict <45% duty-cycle clamp */
    if (ctrl < (int32_t)DUTY_MIN) {
        ctrl = (int32_t)DUTY_MIN;
    } else if (ctrl > (int32_t)DUTY_MAX) {
        ctrl = (int32_t)DUTY_MAX;
    }

    OCR1A = (uint16_t)ctrl;

    /* Start next ADC conversion */
    ADCSRA |= (1U << ADSC);
}

static void pwm_init(void)
{
    /* PB1 (OC1A) as output */
    DDRB |= (1U << PB1);
    PORTB &= (uint8_t)~(1U << PB1);

    /* Fast PWM Mode 14: WGM13:0 = 1110, non-inverting OC1A, prescaler = 1 */
    TCCR1A = (1U << COM1A1) | (1U << WGM11);
    TCCR1B = (1U << WGM13) | (1U << WGM12) | (1U << CS10);
    ICR1 = PWM_TOP;
    OCR1A = 0U;
}

static void adc_init(void)
{
    /* AVCC reference (5V), right-adjusted, channel ADC0 (PC0) */
    ADMUX = (1U << REFS0);
    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1U << ADC0D);
    /* Enable ADC, interrupt enabled, prescaler = 128 (125 kHz ADC clock) */
    ADCSRA = (1U << ADEN) | (1U << ADIE) |
             (1U << ADPS2) | (1U << ADPS1) | (1U << ADPS0);
    /* Kick off first conversion */
    ADCSRA |= (1U << ADSC);
}

int main(void)
{
    pwm_init();
    adc_init();
    sei();

    for (;;) {
        /* All control executes in ADC_vect ISR */
    }
}
