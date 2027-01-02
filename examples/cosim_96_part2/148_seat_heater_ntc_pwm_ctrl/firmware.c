/*
 * Example 148: Automotive 12V Heated Seat Carbon-Mat PWM Controller
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB1 (OC1A, do9) - Heater MOSFET PWM (Timer1 Fast PWM mode 14, 10 kHz)
 *   PB0 (do8)       - WARM_OK status (HIGH when seat reaches ~40C / 3.0V)
 *
 * Input:
 *   PC0 (ADC0, ch 16) - NTC thermistor voltage divider (5.0V pull-up, R0=10k):
 *                       Cold  (v_temp=1.0V) -> V_ntc=3.84V -> ADC ~787
 *                       40C   (v_temp=3.0V) -> V_ntc=2.50V -> ADC ~512
 *                       OverT (v_temp>4.4V) -> V_ntc<1.50V -> ADC <307 (cutoff)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PIN_WARM_OK       PB0
#define PIN_HEAT_PWM      PB1

#define PWM_TOP           1599u  /* 16 MHz / (1 * (1599 + 1)) = 10 kHz */
#define DUTY_OFF          0u
#define DUTY_FULL         1599u  /* 100% rapid warm-up */
#define DUTY_MAX          1520u  /* 95% PI max */
#define DUTY_MIN          0u

#define NTC_TARGET_ADC    512    /* v_temp = 3.0V (40C) -> V_ntc = 2.50V */
#define NTC_WARMUP_BAND   60     /* Use 100% duty while ADC > 572 (cold) */
#define NTC_OVERTEMP_ADC  307u   /* Over-temp safety cutoff (< 1.50V) */

#define NTC_OK_MIN        470u   /* ~3.25V max */
#define NTC_OK_MAX        554u   /* ~2.75V min */
#define OK_DEBOUNCE       10u

/* PI gains (Q8 fixed-point, updated every 100 us) */
#define KP_Q8             1600   /* ~6.25 counts per ADC error */
#define KI_Q8             128    /* ~0.50 counts per ADC error per 100 us */
#define INT_MAX_Q8        (1520L * 256L)
#define INT_MIN_Q8        (0L)

static void gpio_init(void)
{
    DDRB |= (1u << PIN_WARM_OK) | (1u << PIN_HEAT_PWM);
    PORTB &= (uint8_t)~(1u << PIN_WARM_OK);
}

static void timer1_pwm_init(void)
{
    /* Fast PWM mode 14: WGM13:0 = 1110, TOP = ICR1, non-inverting OC1A */
    TCCR1A = (1u << COM1A1) | (1u << WGM11);
    TCCR1B = (1u << WGM13) | (1u << WGM12) | (1u << CS10);
    ICR1 = PWM_TOP;
    OCR1A = DUTY_FULL;
}

static void adc_init(void)
{
    /* AVcc (5.0V) reference, right-adjusted, channel 0 (PC0/ADC0) */
    ADMUX = (1u << REFS0);
    /* Enable ADC, prescaler 16 (1 MHz ADC clock) */
    ADCSRA = (1u << ADEN) | (1u << ADPS2);
    ADCSRB = 0u;
    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1u << ADC0D);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1u << ADSC);
    while (ADCSRA & (1u << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void)
{
    uint8_t warmup = 1u;
    uint8_t ok_cnt = 0u;
    int32_t int_q8 = 800L * 256L; /* Preload ~50% steady-state duty */

    gpio_init();
    adc_init();
    timer1_pwm_init();

    for (;;) {
        /* Sync to 10 kHz Timer1 PWM cycle (100 us) */
        while (!(TIFR1 & (1u << TOV1))) {
            /* wait for PWM cycle */
        }
        TIFR1 = (1u << TOV1);

        uint16_t ntc_adc = adc_read_ch0();
        uint16_t duty;

        /* Hardware over-temperature safety cutoff */
        if (ntc_adc < NTC_OVERTEMP_ADC) {
            duty = DUTY_OFF;
            PORTB &= (uint8_t)~(1u << PIN_WARM_OK);
            ok_cnt = 0u;
        } else if (warmup && ((int32_t)ntc_adc > (NTC_TARGET_ADC + NTC_WARMUP_BAND))) {
            /* Full 100% rapid warm-up until approaching 3.0V setpoint */
            duty = DUTY_FULL;
        } else {
            warmup = 0u;

            /* NTC sign: higher ADC means colder -> positive error increases duty */
            int32_t err = (int32_t)ntc_adc - NTC_TARGET_ADC;
            int32_t next_int = int_q8 + (int32_t)KI_Q8 * err;

            if (next_int > INT_MAX_Q8) {
                next_int = INT_MAX_Q8;
            } else if (next_int < INT_MIN_Q8) {
                next_int = INT_MIN_Q8;
            }

            int32_t u_q8 = ((int32_t)KP_Q8 * err) + next_int;
            int32_t raw_duty = u_q8 >> 8;

            if (raw_duty < (int32_t)DUTY_MIN) {
                duty = DUTY_MIN;
            } else if (raw_duty > (int32_t)DUTY_MAX) {
                duty = DUTY_MAX;
            } else {
                duty = (uint16_t)raw_duty;
                int_q8 = next_int;
            }

            if ((ntc_adc >= NTC_OK_MIN) && (ntc_adc <= NTC_OK_MAX)) {
                if (ok_cnt < OK_DEBOUNCE) {
                    ok_cnt++;
                } else {
                    PORTB |= (1u << PIN_WARM_OK);
                }
            } else {
                ok_cnt = 0u;
                PORTB &= (uint8_t)~(1u << PIN_WARM_OK);
            }
        }

        OCR1A = duty;
    }

    return 0;
}
