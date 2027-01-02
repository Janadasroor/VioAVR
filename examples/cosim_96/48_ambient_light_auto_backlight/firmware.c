/*
 * Photodiode Ambient-Light Sensor (ALS) Automatic Display Backlight Controller
 * Target: ATmega328P @ 16 MHz
 *
 * - ADC0 (PC0, channel=16) samples TIA output (R_f=10k, C_f=10nF):
 *     Dark     (10uA)  -> 0.10V (~20 counts)  -> 15% PWM
 *     Indoor   (100uA) -> 1.00V (~205 counts) -> 50% PWM
 *     Sunlight (400uA) -> 4.00V (~818 counts) -> 95% PWM
 * - EMA smoothing (alpha = 0.25) + hysteresis zone selection
 * - Timer1 Fast PWM Mode 14 (50 kHz, TOP=ICR1=319) on PB1 (OC1A / do9)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define PWM_TOP         399U     /* 16 MHz / (8 * (399 + 1)) = 5 kHz */
#define DUTY_DARK       60U      /* 15% of 400 */
#define DUTY_INDOOR     200U     /* 50% of 400 */
#define DUTY_SUNLIGHT   380U     /* 95% of 400 */

/* Hysteresis thresholds (AVCC = 5.0V, 10-bit ADC) */
#define TH_DARK_TO_IND  115U     /* ~0.56V */
#define TH_IND_TO_DARK  85U      /* ~0.42V */
#define TH_IND_TO_SUN   520U     /* ~2.54V */
#define TH_SUN_TO_IND   450U     /* ~2.20V */

typedef enum {
    ALS_DARK = 0,
    ALS_INDOOR,
    ALS_SUNLIGHT
} als_zone_t;

static volatile uint16_t   ema_adc  = 20U;
static volatile als_zone_t als_zone = ALS_DARK;

ISR(ADC_vect)
{
    uint16_t sample = ADC;

    /* EMA smoothing: y[n] = (3 * y[n-1] + x[n]) / 4 */
    uint16_t filt = (uint16_t)(((uint32_t)ema_adc * 3UL + (uint32_t)sample) >> 2);
    ema_adc = filt;

    als_zone_t z = als_zone;
    if (z == ALS_DARK) {
        if (filt >= TH_IND_TO_SUN) {
            z = ALS_SUNLIGHT;
        } else if (filt >= TH_DARK_TO_IND) {
            z = ALS_INDOOR;
        }
    } else if (z == ALS_INDOOR) {
        if (filt >= TH_IND_TO_SUN) {
            z = ALS_SUNLIGHT;
        } else if (filt <= TH_IND_TO_DARK) {
            z = ALS_DARK;
        }
    } else { /* ALS_SUNLIGHT */
        if (filt <= TH_IND_TO_DARK) {
            z = ALS_DARK;
        } else if (filt <= TH_SUN_TO_IND) {
            z = ALS_INDOOR;
        }
    }
    als_zone = z;

    if (z == ALS_DARK) {
        OCR1A = DUTY_DARK;
    } else if (z == ALS_INDOOR) {
        OCR1A = DUTY_INDOOR;
    } else {
        OCR1A = DUTY_SUNLIGHT;
    }

    ADCSRA |= (1U << ADSC);
}

static void pwm_init(void)
{
    DDRB |= (1U << PB1);
    PORTB &= (uint8_t)~(1U << PB1);

    /* Fast PWM Mode 14: TOP = ICR1, non-inverting OC1A, prescaler = 8 (5 kHz) */
    TCCR1A = (1U << COM1A1) | (1U << WGM11);
    TCCR1B = (1U << WGM13) | (1U << WGM12) | (1U << CS11);
    ICR1   = PWM_TOP;
    OCR1A  = DUTY_DARK;
}

static void adc_init(void)
{
    ADMUX  = (1U << REFS0);            /* AVCC ref (5.0V), ADC0 */
    DIDR0  = (1U << ADC0D);
    /* Prescaler = 64 (250 kHz -> ~52 us/sample) */
    ADCSRA = (1U << ADEN) | (1U << ADIE) | (1U << ADPS2) | (1U << ADPS1);
    ADCSRA |= (1U << ADSC);
}

int main(void)
{
    pwm_init();
    adc_init();
    sei();

    for (;;) {
        /* All control runs in ADC_vect ISR */
    }
}
