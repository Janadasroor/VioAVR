#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Drive-by-Wire Electronic Throttle Control (ETC) H-Bridge Servo
 * with Dual-TPS Safety Check
 * MCU: ATmega328P @ 16 MHz
 *
 * H-bridge PWM : PB1 (OC1A / do9, forward), PB2 (OC1B / do10, reverse)
 *                Timer1 8-bit Fast PWM Mode 5 @ 62.5 kHz
 * TPS_OK flag  : PB0 (do8), HIGH when |TPS1 + TPS2 - 5.0V| < 0.30V
 * Sensors      : ADC0 (PC0, ch16) = TPS1 (0.5..4.5V)
 *                ADC1 (PC1, ch17) = TPS2 (5.0 - TPS1)
 *                ADC2 (PC2, ch18) = Accelerator pedal (1.5V -> 3.5V)
 */

#define TPS_SUM_NOM_ADC   1023
#define TPS_SUM_TOL_ADC   61      /* ~0.30 V tolerance at 5.0 V AVcc */

#define PWM_MAX           255
/* Fixed-point PID gains (Q8 scale) */
#define KP_Q8             96
#define KI_Q8             24
#define KD_Q8             0
#define INTEG_MAX         ((int32_t)PWM_MAX * 256 / KI_Q8)

static void io_init(void)
{
    /* PB0 (TPS_OK), PB1 (OC1A), PB2 (OC1B) as outputs */
    DDRB  |= (1U << DDB0) | (1U << DDB1) | (1U << DDB2);
    PORTB &= (uint8_t)~((1U << PORTB0) | (1U << PORTB1) | (1U << PORTB2));
}

static void pwm_init(void)
{
    /* Timer1 Fast PWM 8-bit (Mode 5), non-inverting OC1A & OC1B, prescaler = 1 -> 62.5 kHz */
    TCCR1A = (1U << COM1A1) | (1U << COM1B1) | (1U << WGM10);
    TCCR1B = (1U << WGM12)  | (1U << CS10);
    OCR1A  = 0U;
    OCR1B  = 0U;
}

static void adc_init(void)
{
    /* AVcc reference (5.0V), prescaler 32 -> 500 kHz ADC clock */
    ADMUX  = (1U << REFS0);
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0);
}

static uint16_t adc_read(uint8_t ch)
{
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

static int16_t abs16(int16_t x)
{
    return (x < 0) ? (int16_t)(-x) : x;
}

int main(void)
{
    int32_t integ    = 0;
    int32_t prev_err = 0;

    io_init();
    pwm_init();
    adc_init();

    /* Discard initial dummy conversion */
    (void)adc_read(0U);

    for (;;) {
        uint16_t tps1  = adc_read(0U);
        uint16_t tps2  = adc_read(1U);
        uint16_t pedal = adc_read(2U);

        /* Dual-TPS plausibility / redundancy check */
        int16_t sum_err = (int16_t)((int16_t)tps1 + (int16_t)tps2 - TPS_SUM_NOM_ADC);
        if (abs16(sum_err) >= TPS_SUM_TOL_ADC) {
            /* Safety fault: clear TPS_OK and de-energize H-bridge (limp-home) */
            PORTB &= (uint8_t)~(1U << PORTB0);
            OCR1A  = 0U;
            OCR1B  = 0U;
            integ  = 0;
            continue;
        }

        PORTB |= (1U << PORTB0);

        /* PID position controller tracking pedal setpoint */
        int32_t err   = (int32_t)pedal - (int32_t)tps1;
        int32_t deriv = err - prev_err;
        prev_err = err;

        integ += err;
        if (integ > INTEG_MAX) {
            integ = INTEG_MAX;
        } else if (integ < -INTEG_MAX) {
            integ = -INTEG_MAX;
        }

        int32_t u = (err * KP_Q8 + integ * KI_Q8 + deriv * KD_Q8) >> 8;
        if (u > PWM_MAX) {
            u = PWM_MAX;
        } else if (u < -PWM_MAX) {
            u = -PWM_MAX;
        }

        if (u >= 0) {
            OCR1A = (uint16_t)u;
            OCR1B = 0U;
        } else {
            OCR1A = 0U;
            OCR1B = (uint16_t)(-u);
        }
    }

    return 0;
}
