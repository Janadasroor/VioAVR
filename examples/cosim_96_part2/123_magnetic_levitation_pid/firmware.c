#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Pin assignments on PORTB:
 *   PB0 (do8) -> LEV_LOCK (asserted high when ball is locked near 2.5 V)
 *   PB1 (do9) -> OC1A 62.5 kHz PWM driving low-side coil MOSFET
 */
#define LEV_LOCK_BIT    (1U << PB0)
#define PWM_TOP         255U    /* 16 MHz / 256 = 62.5 kHz Fast PWM */
#define PWM_EQ_DUTY     128U    /* ~50% duty (~1.5 A equilibrium current) */

/*
 * Gap sensor on ADC0 (PC0 = channel 16), AVcc = 5.0 V:
 *   z_ref = 2.50 V -> 512 counts
 *   Lock band: +/- 20 counts (+/- 0.098 V) for 12 consecutive samples
 */
#define Z_REF_ADC       512
#define LOCK_BAND_ADC   20
#define LOCK_COUNT_REQ  12U

/* Fixed-point PID gains (Q4 scaled by 16) */
#define KP_Q4           64      /* 4.0 duty counts per ADC LSB */
#define KI_Q4           1       /* 0.0625 duty counts per (ADC LSB * step) */
#define KD_Q4           1600    /* 100.0 duty counts per delta-ADC LSB (strong lead damping) */
#define INT_LIMIT       512

static void pwm_init(void) {
    DDRB |= (uint8_t)((1U << PB1) | LEV_LOCK_BIT);
    PORTB &= (uint8_t)~LEV_LOCK_BIT;

    /* Timer1 Mode 14: Fast PWM, TOP = ICR1 (255), 62.5 kHz, non-inverting OC1A */
    ICR1 = PWM_TOP;
    OCR1A = PWM_EQ_DUTY;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void adc_init(void) {
    /* Reference = AVcc (5.0 V), ADC0 (PC0) */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Enable ADC, prescaler = 32 (500 kHz ADC clock @ 16 MHz, ~26 us/sample) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read0(void) {
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion complete */
    }
    return ADC;
}

int main(void) {
    int16_t prev_err = 0;
    int32_t integral = 0;
    uint8_t lock_cnt = 0U;

    pwm_init();
    adc_init();

    while (1) {
        int16_t z_adc = (int16_t)adc_read0();
        /* Positive error => ball dropped below setpoint (z > 2.5 V) => more coil current */
        int16_t err = (int16_t)(z_adc - Z_REF_ADC);
        int16_t deriv = (int16_t)(err - prev_err);
        prev_err = err;

        integral += (int32_t)err;
        if (integral > INT_LIMIT) {
            integral = INT_LIMIT;
        } else if (integral < -INT_LIMIT) {
            integral = -INT_LIMIT;
        }

        int32_t out_q4 = ((int32_t)KP_Q4 * err)
                       + ((int32_t)KI_Q4 * integral)
                       + ((int32_t)KD_Q4 * deriv);
        int32_t duty = (int32_t)PWM_EQ_DUTY + (out_q4 >> 4);

        if (duty < 0) {
            duty = 0;
        } else if (duty > (int32_t)PWM_TOP) {
            duty = (int32_t)PWM_TOP;
        }
        OCR1A = (uint16_t)duty;

        /* Lock detector */
        int16_t abs_err = (err < 0) ? (int16_t)(-err) : err;
        if (abs_err <= LOCK_BAND_ADC) {
            if (lock_cnt < LOCK_COUNT_REQ) {
                lock_cnt++;
            } else {
                PORTB |= LEV_LOCK_BIT;
            }
        } else {
            lock_cnt = 0U;
            PORTB &= (uint8_t)~LEV_LOCK_BIT;
        }
    }

    return 0;
}
