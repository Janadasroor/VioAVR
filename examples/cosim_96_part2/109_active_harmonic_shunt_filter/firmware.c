/*
 * Shunt Active Power Filter (3rd-Harmonic Current Canceller)
 * Target: ATmega328P @ 16 MHz (VioAVR + VioMATRIXC co-simulation)
 *
 * Non-linear load draws 1.0 A @ 50 Hz + 0.4 A @ 150 Hz (3rd harmonic).
 * ADC0 (PC0 / channel 16): Samples load current (2.5 V midpoint, 1.0 V/A).
 * Timer0 CTC: 2 kHz sample rate (40 samples per 50 Hz cycle).
 * Sliding DFT (k = 3) extracts the 3rd-harmonic current in real time.
 * After one full cycle (t >= 20 ms), PB0 (APF_EN / do8) goes HIGH and
 * Timer1 OC1A (PB1 / do9, 62.5 kHz Fast PWM) drives the LC filter +
 * shunt current-injection stage to cancel the 3rd-harmonic component.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define N_SAMPLES    40U     /* 2000 Hz / 50 Hz = 40 samples per cycle */
#define ADC_MID      512     /* 2.5 V zero-current offset */
#define PWM_TOP      255U    /* 16 MHz / (1 * 256) = 62.5 kHz Fast PWM */
#define PWM_MID      128

/*
 * 3rd-harmonic DFT basis tables scaled by 127 (Q7):
 *   cos(2*pi*3*n / 40), sin(2*pi*3*n / 40) for n = 0..39
 */
static const int8_t kCos3[N_SAMPLES] = {
     127,  113,   75,   20,  -39,  -90, -121, -125, -103,  -58,
       0,   58,  103,  125,  121,   90,   39,  -20,  -75, -113,
    -127, -113,  -75,  -20,   39,   90,  121,  125,  103,   58,
       0,  -58, -103, -125, -121,  -90,  -39,   20,   75,  113
};

static const int8_t kSin3[N_SAMPLES] = {
       0,   58,  103,  125,  121,   90,   39,  -20,  -75, -113,
    -127, -113,  -75,  -20,   39,   90,  121,  125,  103,   58,
       0,  -58, -103, -125, -121,  -90,  -39,   20,   75,  113,
     127,  113,   75,   20,  -39,  -90, -121, -125, -103,  -58
};

static volatile int16_t  g_buf[N_SAMPLES];
static volatile int32_t  g_re3 = 0;   /* Sum x[n] * cos3[n] (Q7) */
static volatile int32_t  g_im3 = 0;   /* Sum x[n] * sin3[n] (Q7) */
static volatile uint8_t  g_idx = 0;
static volatile uint8_t  g_sample_cnt = 0;
static volatile uint8_t  g_apf_active = 0;

ISR(TIMER0_COMPA_vect)
{
    /* Read latest ADC0 result (from previous 0.5 ms tick), centered at 0 */
    int16_t x = (int16_t)ADC - ADC_MID;

    /* Start next ADC0 conversion immediately */
    ADCSRA |= (uint8_t)(1U << ADSC);

    uint8_t idx = g_idx;
    int16_t old_x = g_buf[idx];
    int32_t c3 = (int32_t)kCos3[idx];
    int32_t s3 = (int32_t)kSin3[idx];

    /* Sliding DFT update for k = 3 (150 Hz) */
    g_buf[idx] = x;
    int32_t dx = (int32_t)(x - old_x);
    int32_t re3 = g_re3 + dx * c3;
    int32_t im3 = g_im3 + dx * s3;
    g_re3 = re3;
    g_im3 = im3;

    /* Advance circular index */
    uint8_t next_idx = (uint8_t)(idx + 1U);
    if (next_idx >= N_SAMPLES) {
        next_idx = 0;
    }
    g_idx = next_idx;

    /* Wait 1 full cycle (20 ms = 40 samples) before enabling active cancellation */
    if (!g_apf_active) {
        uint8_t cnt = (uint8_t)(g_sample_cnt + 1U);
        g_sample_cnt = cnt;
        if (cnt >= N_SAMPLES) {
            g_apf_active = 1U;
            PORTB |= (uint8_t)(1U << PB0); /* Assert APF_EN (do8) */
        }
        OCR1A = (uint16_t)PWM_MID;
        return;
    }

    /*
     * Reconstruct 3rd-harmonic current with +1.5-sample phase lead to compensate
     * ADC hold (0.5 ms) + ZOH midpoint (0.25 ms). Using +1 sample (+0.5 ms) or
     * +2 samples (+1.0 ms) leaves only ~13.5 deg residual at 150 Hz.
     */
    uint8_t lead_idx = (uint8_t)(idx + 2U);
    if (lead_idx >= N_SAMPLES) {
        lead_idx = (uint8_t)(lead_idx - N_SAMPLES);
    }

    int32_t dot = (re3 >> 7) * (int32_t)kCos3[lead_idx] +
                  (im3 >> 7) * (int32_t)kSin3[lead_idx];
    int32_t delta = dot >> 14;

    int32_t duty = (int32_t)PWM_MID + delta;
    if (duty < 0) {
        duty = 0;
    } else if (duty > (int32_t)PWM_TOP) {
        duty = (int32_t)PWM_TOP;
    }
    OCR1A = (uint16_t)duty;
}

static void gpio_pwm_init(void)
{
    /* PB0 (APF_EN) and PB1 (OC1A PWM) as outputs */
    PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1));
    DDRB  |= (uint8_t)((1U << PB0) | (1U << PB1));

    /*
     * Timer1 Mode 14: Fast PWM, TOP = ICR1 = 255 -> 62.5 kHz
     * OC1A non-inverting (COM1A1 = 1)
     */
    ICR1  = PWM_TOP;
    OCR1A = PWM_MID;
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << WGM12) | (1U << CS10));
}

static void adc_init(void)
{
    /* AVCC (5.0 V) reference, ADC0 (PC0), right-adjusted */
    ADMUX = (uint8_t)(1U << REFS0);
    /* Prescaler = 64 (250 kHz ADC clock -> 52 us conversion time) */
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS1));
    /* Kick off first conversion so result is ready on first 0.5 ms tick */
    ADCSRA |= (uint8_t)(1U << ADSC);
}

static void timer0_init(void)
{
    /* CTC mode, prescaler = 64 -> 250 kHz; OCR0A = 124 -> 2000 Hz (0.5 ms) */
    TCCR0A = (uint8_t)(1U << WGM01);
    OCR0A  = 124U;
    TIMSK0 = (uint8_t)(1U << OCIE0A);
    TCCR0B = (uint8_t)((1U << CS01) | (1U << CS00));
}

int main(void)
{
    for (uint8_t i = 0; i < N_SAMPLES; ++i) {
        g_buf[i] = 0;
    }

    gpio_pwm_init();
    adc_init();
    timer0_init();
    sei();

    for (;;) {
        /* Real-time DFT extraction & harmonic cancellation run in TIMER0_COMPA_vect */
    }
}
