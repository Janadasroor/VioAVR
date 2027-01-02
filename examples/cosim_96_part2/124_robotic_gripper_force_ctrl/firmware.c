/*
 * Example 124: Robotic Prosthetic Gripper Adaptive Force-Feedback Controller
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB1 (OC1A, do9) - Motor PWM drive (Timer1 Fast PWM mode 14, 20 kHz, TOP=799)
 *   PB0 (do8)       - GRIP_HOLD status (HIGH when fragile grip force locked)
 *
 * Inputs:
 *   PC0 (ADC0, ch 16) - FSR contact force sensor (target: 2.00V -> ADC 410)
 *   PC1 (ADC1, ch 17) - Motor current sense (1.0 V/A, limit: 2.5A -> ADC 512)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PIN_GRIP_HOLD    PB0
#define PIN_MOTOR_PWM    PB1

#define PWM_TOP          799u   /* 16 MHz / (1 * (799 + 1)) = 20 kHz */
#define DUTY_MIN         80u    /* 10% min duty */
#define DUTY_MAX         640u   /* 80% max duty */
#define DUTY_APPROACH    400u   /* 50% approach duty */

#define FORCE_CONTACT    35u    /* ~0.17V FSR threshold to enter force regulation */
#define FORCE_TARGET     410    /* 2.00V fragile setpoint (2.00 / 5.0 * 1024) */
#define FORCE_HOLD_MIN   358u   /* 1.75V lower hold window */
#define FORCE_HOLD_MAX   461u   /* 2.25V upper hold window */
#define CURR_LIMIT_ADC   512u   /* 2.50A current ceiling */

#define KP_Q8            40     /* Proportional gain (Q8) */
#define KI_Q8            6      /* Integral gain (Q8) */
#define INT_MAX_Q8       (640L * 256L)
#define INT_MIN_Q8       (80L * 256L)
#define HOLD_DEBOUNCE    12u

static void gpio_init(void)
{
    DDRB |= (1u << PIN_GRIP_HOLD) | (1u << PIN_MOTOR_PWM);
    PORTB &= (uint8_t)~(1u << PIN_GRIP_HOLD);
}

static void timer1_pwm_init(void)
{
    /* Fast PWM mode 14: WGM13:0 = 1110, TOP = ICR1, non-inverting OC1A */
    TCCR1A = (1u << COM1A1) | (1u << WGM11);
    TCCR1B = (1u << WGM13) | (1u << WGM12) | (1u << CS10);
    ICR1 = PWM_TOP;
    OCR1A = DUTY_APPROACH;
}

static void adc_init(void)
{
    /* AVcc (5.0V) reference, right-adjusted */
    ADMUX = (1u << REFS0);
    /* Enable ADC, prescaler 16 (1 MHz ADC clock) */
    ADCSRA = (1u << ADEN) | (1u << ADPS2);
    ADCSRB = 0u;
    /* Disable digital input buffers on ADC0 and ADC1 */
    DIDR0 = (1u << ADC0D) | (1u << ADC1D);
}

static uint16_t adc_read(uint8_t ch)
{
    ADMUX = (uint8_t)((1u << REFS0) | (ch & 0x07u));
    ADCSRA |= (1u << ADSC);
    while (ADCSRA & (1u << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static uint16_t clamp_duty(int32_t d)
{
    if (d < (int32_t)DUTY_MIN) {
        return DUTY_MIN;
    }
    if (d > (int32_t)DUTY_MAX) {
        return DUTY_MAX;
    }
    return (uint16_t)d;
}

int main(void)
{
    uint8_t in_contact = 0u;
    uint8_t hold_cnt = 0u;
    int32_t int_q8 = (int32_t)DUTY_APPROACH * 256L;
    uint16_t duty = DUTY_APPROACH;

    gpio_init();
    adc_init();
    timer1_pwm_init();

    for (;;) {
        /* Synchronize control loop to 20 kHz Timer1 period (50 us) */
        while (!(TIFR1 & (1u << TOV1))) {
            /* wait for PWM cycle */
        }
        TIFR1 = (1u << TOV1);

        uint16_t force_adc = adc_read(0u);
        uint16_t curr_adc = adc_read(1u);

        if (!in_contact) {
            if (force_adc >= FORCE_CONTACT) {
                in_contact = 1u;
                int_q8 = (int32_t)duty * 256L;
            } else {
                duty = DUTY_APPROACH;
            }
        } else {
            int32_t err = (int32_t)FORCE_TARGET - (int32_t)force_adc;
            int32_t next_int = int_q8 + (int32_t)KI_Q8 * err;

            if (next_int > INT_MAX_Q8) {
                next_int = INT_MAX_Q8;
            } else if (next_int < INT_MIN_Q8) {
                next_int = INT_MIN_Q8;
            }

            int32_t u_q8 = ((int32_t)KP_Q8 * err) + next_int;
            duty = clamp_duty(u_q8 >> 8);

            if (!((duty == DUTY_MAX && err > 0) || (duty == DUTY_MIN && err < 0))) {
                int_q8 = next_int;
            }

            /* Current limiting / anti-crush guard */
            if (curr_adc > CURR_LIMIT_ADC && duty > DUTY_MIN) {
                duty = (uint16_t)(duty - 10u);
                if (duty < DUTY_MIN) {
                    duty = DUTY_MIN;
                }
            }

            /* Assert GRIP_HOLD when force stabilizes within fragile window */
            if ((force_adc >= FORCE_HOLD_MIN) && (force_adc <= FORCE_HOLD_MAX)) {
                if (hold_cnt < HOLD_DEBOUNCE) {
                    hold_cnt++;
                } else {
                    PORTB |= (1u << PIN_GRIP_HOLD);
                }
            } else {
                hold_cnt = 0u;
                PORTB &= (uint8_t)~(1u << PIN_GRIP_HOLD);
            }
        }

        OCR1A = duty;
    }

    return 0;
}
