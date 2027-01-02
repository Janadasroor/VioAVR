/*
 * Example 100: Switched-Capacitor Negative Rail Charge Pump (+5V -> -4.0V)
 * MCU: ATmega328P @ 16 MHz
 *
 * Pump Drive:  PB1 (OC1A, do9), Timer1 Fast PWM mode 14 (TOP=ICR1=319 -> 50 kHz)
 *              50% duty (OCR1A=160) when pumping; pulse-skipped (OCR1A=0) when
 *              Vneg <= -4.0V.
 * Feedback:    PC0 (ADC0, channel 16), level-shifted voltage:
 *                Vfb = 2.5 + 0.5 * Vneg
 *              At Vneg =  0.0V -> Vfb = 2.50V -> ADC ~= 512 (AVcc = 5.0V)
 *              At Vneg = -4.0V -> Vfb = 0.50V -> ADC ~= 102
 *              (More negative Vneg => lower Vfb => lower ADC reading.)
 * Status Out:  PB0 (do8), NEG_OK asserted HIGH when Vneg is within [-4.30V, -3.70V]
 *              (ADC in [72, 133]) after startup settling.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP          319u   /* 16 MHz / (1 * (319 + 1)) = 50 kHz */
#define PWM_DUTY_50      160u   /* 50% push-pull charge pump drive */
#define PWM_SKIP         0u     /* Pulse-skip (hold drive LOW) */

/* Target: Vneg = -4.0V -> Vfb = 2.5 + 0.5*(-4.0) = 0.50V -> 0.50/5.0*1024 = 102 */
#define ADC_TARGET_HIGH  104u   /* Resume pumping when Vfb > ~0.508V (Vneg > -3.98V) */
#define ADC_TARGET_LOW   101u   /* Skip pulse when Vfb <= ~0.493V (Vneg <= -4.01V) */

/* NEG_OK window: -4.30V <= Vneg <= -3.70V -> 0.35V <= Vfb <= 0.65V -> ADC [72, 133] */
#define ADC_OK_MIN       72u
#define ADC_OK_MAX       133u
#define OK_DEBOUNCE_CNT  10u

static void gpio_init(void)
{
    /* PB0 (NEG_OK, do8) and PB1 (OC1A pump drive, do9) as outputs */
    DDRB |= (1u << PB0) | (1u << PB1);
    PORTB &= (uint8_t)~((1u << PB0) | (1u << PB1));
}

static void timer1_pwm_init(void)
{
    /* Fast PWM mode 14: WGM13:0 = 1110, TOP = ICR1, non-inverting OC1A */
    TCCR1A = (1u << COM1A1) | (1u << WGM11);
    TCCR1B = (1u << WGM13) | (1u << WGM12) | (1u << CS10); /* prescaler = 1 */
    ICR1 = PWM_TOP;
    OCR1A = PWM_DUTY_50;
}

static void adc_init(void)
{
    /* AVcc (5.0V) reference, right-adjusted, channel 0 (PC0/ADC0) */
    ADMUX = (1u << REFS0);

    /* Enable ADC, prescaler 16 (1 MHz ADC clock -> ~13 us per conversion) */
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
    uint8_t pumping = 1u;
    uint8_t ok_cnt = 0u;

    gpio_init();
    adc_init();
    timer1_pwm_init();

    for (;;) {
        /* Run control loop once per 50 kHz Timer1 cycle (20 us) */
        while (!(TIFR1 & (1u << TOV1))) {
            /* wait for cycle boundary */
        }
        TIFR1 = (1u << TOV1);

        uint16_t adc_val = adc_read_ch0();

        /* Hysteretic pulse-skipping regulation around Vneg = -4.0V */
        if (pumping) {
            if (adc_val <= ADC_TARGET_LOW) {
                pumping = 0u;
                OCR1A = PWM_SKIP;
            } else {
                OCR1A = PWM_DUTY_50;
            }
        } else {
            if (adc_val >= ADC_TARGET_HIGH) {
                pumping = 1u;
                OCR1A = PWM_DUTY_50;
            } else {
                OCR1A = PWM_SKIP;
            }
        }

        /* Assert NEG_OK on PB0 when Vneg stays within regulation window */
        if ((adc_val >= ADC_OK_MIN) && (adc_val <= ADC_OK_MAX)) {
            if (ok_cnt < OK_DEBOUNCE_CNT) {
                ok_cnt++;
            } else {
                PORTB |= (1u << PB0);
            }
        } else {
            ok_cnt = 0u;
            PORTB &= (uint8_t)~(1u << PB0);
        }
    }

    return 0;
}
