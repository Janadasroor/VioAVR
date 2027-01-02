#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/* 40 kHz Fast PWM on PB1 (OC1A): TOP = F_CPU / 40000 - 1 = 399 (400 counts) */
#define PWM_TOP             399U
#define PWM_MAX_DUTY        340U    /* 85% max duty cycle clamp */
#define PWM_MIN_DUTY        0U

/*
 * ADC Scaling (AVcc = 5.0V, 10-bit):
 *   ADC0 (PC0): Vrect / 6   (50k/10k divider; 16Vpk -> 2.67V -> ~546 counts)
 *   ADC1 (PC1): I_L * 1.0V/A (0.1 ohm shunt * 10 V/V amp; 1A -> 1.0V -> ~205)
 *   ADC2 (PC2): Vbus / 10   (90k/10k divider; 28V -> 2.80V -> ~573 counts)
 */
#define VBUS_TARGET_ADC     573
#define I_LIM_HARD_ADC      820     /* ~4.0 A instantaneous overcurrent cap */

/* Outer voltage loop (Q8 conductance command g_cmd) */
#define GV_KP_Q4            6       /* proportional gain */
#define GV_KI_Q4            1       /* integral gain */
#define G_MAX_Q8            280     /* max conductance scaling */
#define G_MIN_Q8            16

/* Inner current loop */
#define GI_KP_Q4            10
#define GI_KI_Q4            1
#define I_INT_MAX_Q4        (240L << 4)
#define I_INT_MIN_Q4        (-240L << 4)

static void pwm_init(void) {
    DDRB |= (1U << PB1);
    ICR1 = PWM_TOP;
    OCR1A = 0U;
    /* Timer1 Mode 14: Fast PWM, TOP=ICR1, non-inverting OC1A, prescaler=1 */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void adc_init(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    /* Enable ADC, prescaler=32 (500 kHz ADC clock -> ~26 us/conversion) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
        /* Wait for conversion */
    }
    return ADC;
}

int main(void) {
    int32_t v_int_q4 = ((int32_t)64 << 4);
    int32_t i_int_q4 = 0;

    pwm_init();
    adc_init();

    while (1) {
        int32_t vrect_adc = (int32_t)adc_read(0U);
        int32_t il_adc    = (int32_t)adc_read(1U);
        int32_t vbus_adc  = (int32_t)adc_read(2U);

        /* Outer voltage loop: regulates Vbus to 28V */
        int32_t v_err = (int32_t)VBUS_TARGET_ADC - vbus_adc;
        v_int_q4 += v_err * (int32_t)GV_KI_Q4;
        if (v_int_q4 > ((int32_t)G_MAX_Q8 << 4)) {
            v_int_q4 = ((int32_t)G_MAX_Q8 << 4);
        } else if (v_int_q4 < ((int32_t)G_MIN_Q8 << 4)) {
            v_int_q4 = ((int32_t)G_MIN_Q8 << 4);
        }

        int32_t g_cmd = ((v_err * (int32_t)GV_KP_Q4) + v_int_q4) >> 4;
        if (g_cmd < G_MIN_Q8) {
            g_cmd = G_MIN_Q8;
        } else if (g_cmd > G_MAX_Q8) {
            g_cmd = G_MAX_Q8;
        }

        /* Shape inductor current reference proportional to rectified AC input */
        int32_t i_ref = (g_cmd * vrect_adc) >> 8;
        if (i_ref > I_LIM_HARD_ADC) {
            i_ref = I_LIM_HARD_ADC;
        }

        /* Duty feedforward: D_ff = 1 - Vrect / Vbus (scaled: Vbus=10*x, Vrect=6*y) */
        int32_t d_ff = 0;
        int32_t vbus_scaled = vbus_adc * 10;
        int32_t vrect_scaled = vrect_adc * 6;
        if (vbus_scaled > 100 && vrect_scaled < vbus_scaled) {
            d_ff = ((vbus_scaled - vrect_scaled) * (int32_t)(PWM_TOP + 1U)) / vbus_scaled;
        }

        /* Inner current loop PI correction */
        int32_t i_err = i_ref - il_adc;
        i_int_q4 += i_err * (int32_t)GI_KI_Q4;
        if (i_int_q4 > I_INT_MAX_Q4) {
            i_int_q4 = I_INT_MAX_Q4;
        } else if (i_int_q4 < I_INT_MIN_Q4) {
            i_int_q4 = I_INT_MIN_Q4;
        }

        int32_t d_corr = ((i_err * (int32_t)GI_KP_Q4) + i_int_q4) >> 4;
        int32_t duty = d_ff + d_corr;

        /* Instantaneous overcurrent protection */
        if (il_adc >= I_LIM_HARD_ADC) {
            duty = 0;
        }

        if (duty < (int32_t)PWM_MIN_DUTY) {
            duty = (int32_t)PWM_MIN_DUTY;
        } else if (duty > (int32_t)PWM_MAX_DUTY) {
            duty = (int32_t)PWM_MAX_DUTY;
        }

        OCR1A = (uint16_t)duty;
    }

    return 0;
}
