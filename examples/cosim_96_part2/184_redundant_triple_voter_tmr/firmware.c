/*
 * Flight-Critical Triple Modular Redundancy (TMR) Analog Sensor Voter & Fault Isolator
 * VioAVR + VioMATRIXC Co-Simulation Example 184 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Samples 3 redundant altitude sensors:
 *       S1 -> ADC0 (PC0, channel=16)
 *       S2 -> ADC1 (PC1, channel=17) [stuck-high radiation fault at t = 6.0 ms -> 4.9 V]
 *       S3 -> ADC2 (PC2, channel=18)
 *   - Computes real-time exact 3-channel median voter (zero glitch during hard fault)
 *   - Outputs uncorrupted voted altitude on PB1 (OC1A/do9, Timer1 3.92 kHz PWM -> RC filter)
 *   - Isolates and latches S2_FAULT (PB0/do8 = HIGH) after 3 consecutive disagreements (> ~0.59 V)
 */
#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdint.h>

#define PWM_TOP       255U  /* 16 MHz / (8 * 2 * 255) = 3.92 kHz (255 us period) */
#define FAULT_TH      120L  /* ~0.59 V deviation from voted median flags sensor fault */
#define FAULT_COUNT_N 3U    /* 3 consecutive sweeps to confirm and latch S2_FAULT */

static uint16_t adc_read(uint8_t ch) {
    ADMUX = (uint8_t)((1U << REFS0) | (ch & 0x07U));
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

static inline uint16_t median3(uint16_t a, uint16_t b, uint16_t c) {
    uint16_t t;
    if (a > b) { t = a; a = b; b = t; }
    if (b > c) { t = b; b = c; c = t; }
    if (a > b) { t = a; a = b; b = t; }
    return b;
}

static inline int32_t abs_diff(uint16_t a, uint16_t b) {
    int32_t d = (int32_t)a - (int32_t)b;
    return (d < 0L) ? -d : d;
}

static void hw_init(void) {
    /* PB0 = S2_FAULT, PB1 (OC1A) = V_VOTED PWM */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1));
    PORTB = 0U;

    /* Timer1: Mode 10 (phase-correct PWM, TOP = ICR1 = 255), prescaler = 8 -> 3.92 kHz */
    TCCR1A = 0U;
    TCCR1B = 0U;
    TCNT1  = 0U;
    ICR1   = PWM_TOP;
    OCR1A  = 128U; /* Mid-scale initial output (2.5 V) */
    TCCR1A = (uint8_t)((1U << COM1A1) | (1U << WGM11));
    TCCR1B = (uint8_t)((1U << WGM13) | (1U << CS11));

    /* ADC: AVcc ref, prescaler = 32 (500 kHz ADC clock -> ~26 us/conversion) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

int main(void) {
    uint8_t s2_fault_latched = 0U;
    uint8_t s2_fault_cnt     = 0U;

    hw_init();

    for (;;) {
        uint16_t s1 = adc_read(0U);
        uint16_t s2 = adc_read(1U);
        uint16_t s3 = adc_read(2U);

        uint16_t voted;
        if (s2_fault_latched) {
            /* Once S2 is isolated, output average of healthy pair (S1, S3) */
            voted = (uint16_t)(((uint32_t)s1 + (uint32_t)s3) >> 1);
        } else {
            voted = median3(s1, s2, s3);

            if (abs_diff(s2, voted) >= FAULT_TH) {
                if (++s2_fault_cnt >= FAULT_COUNT_N) {
                    s2_fault_latched = 1U;
                    PORTB |= (uint8_t)(1U << PB0); /* Flag S2_FAULT */
                }
            } else {
                s2_fault_cnt = 0U;
            }
        }

        OCR1A = (uint16_t)(voted >> 2); /* 10-bit ADC -> 8-bit PWM (0..255) */
    }
}
