/*
 * Example 121: Quadcopter Pitch-Axis Dual-Motor Thrust Mixer & Attitude Stabilizer
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs (Timer1 Fast PWM Mode 14, TOP = ICR1 = 1599 -> 10 kHz carrier):
 *   PB1 (OC1A, do9):  Front Motor ESC throttle (M_F = base - u)
 *   PB2 (OC1B, do10): Rear  Motor ESC throttle (M_R = base + u)
 *
 * Input:
 *   PC0 (ADC0, channel = 16): IMU pitch angle theta (2.50 V = 0 deg level -> ADC = 512)
 *
 * Control:
 *   Fixed-point Q8 PID attitude stabilizer rejecting wind-gust torque disturbances
 *   and restoring level hover (2.50 V).
 *   Sign convention:
 *     - Positive torque pitches nose UP (increases theta) when M_R > M_F.
 *     - err = target - theta. When theta > 2.5 V (nose up), err < 0 -> u < 0
 *       -> M_F increases, M_R decreases -> restoring nose-down torque.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP         1599u   /* 16 MHz / 1600 = 10 kHz */
#define BASE_THROTTLE   800     /* 50% hover throttle */
#define THROTTLE_MIN    80
#define THROTTLE_MAX    1520
#define U_MAX           650     /* max differential thrust command */

/* Level hover target: 2.50 V / 5.00 V * 1024 = 512 */
#define ADC_TARGET      512

/* Q8 fixed-point PID gains */
#define KP_Q8           1024    /* 4.00 counts per ADC count */
#define KI_Q8           48      /* 0.1875 integral gain */
#define KD_Q8           1536    /* 6.00 derivative damping */

#define INT_MAX_Q8      ((int32_t)U_MAX * 256L)

static void timer1_esc_init(void)
{
    /* PB1 (OC1A, Front M_F) and PB2 (OC1B, Rear M_R) as outputs */
    DDRB |= (1 << PB1) | (1 << PB2);

    ICR1 = PWM_TOP;
    OCR1A = BASE_THROTTLE;
    OCR1B = BASE_THROTTLE;
    TCNT1 = 0;

    /* Fast PWM Mode 14 (TOP = ICR1), non-inverting OC1A & OC1B, prescaler = 1 */
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
    TIFR1 = (1 << TOV1);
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

static uint16_t clamp_throttle(int32_t val)
{
    if (val < (int32_t)THROTTLE_MIN) {
        return THROTTLE_MIN;
    }
    if (val > (int32_t)THROTTLE_MAX) {
        return THROTTLE_MAX;
    }
    return (uint16_t)val;
}

int main(void)
{
    int32_t integ_q8 = 0;
    int32_t prev_err = 0;
    uint8_t div = 0;

    adc_init();
    timer1_esc_init();

    for (;;) {
        /* Wait for 100 us Timer1 overflow */
        while (!(TIFR1 & (1 << TOV1))) {
            /* wait */
        }
        TIFR1 = (1 << TOV1);

        /* Run PID control loop at 5 kHz (every 200 us) */
        div++;
        if (div < 2u) {
            continue;
        }
        div = 0;

        int32_t theta_adc = (int32_t)adc_read_ch0();
        int32_t err = (int32_t)ADC_TARGET - theta_adc;
        int32_t deriv = err - prev_err;
        prev_err = err;

        integ_q8 += (int32_t)KI_Q8 * err;
        if (integ_q8 > INT_MAX_Q8) {
            integ_q8 = INT_MAX_Q8;
        } else if (integ_q8 < -INT_MAX_Q8) {
            integ_q8 = -INT_MAX_Q8;
        }

        int32_t u_q8 = ((int32_t)KP_Q8 * err) + integ_q8 + ((int32_t)KD_Q8 * deriv);
        int32_t u = u_q8 >> 8;
        if (u > (int32_t)U_MAX) {
            u = U_MAX;
        } else if (u < -(int32_t)U_MAX) {
            u = -U_MAX;
        }

        /* Differential pitch mixer: M_F = base - u, M_R = base + u */
        OCR1A = clamp_throttle((int32_t)BASE_THROTTLE - u);
        OCR1B = clamp_throttle((int32_t)BASE_THROTTLE + u);
    }

    return 0;
}
