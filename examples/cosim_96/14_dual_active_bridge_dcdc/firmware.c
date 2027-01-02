#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * 48V <-> 12V Bidirectional Dual Active Bridge (DAB) DC-DC Converter
 * ATmega328P @ 16 MHz, Single-Phase-Shift (SPS) Control @ 25 kHz
 *
 * - Timer1 Mode 12 (CTC, TOP = ICR1 = 319 -> 20 us half-period = 25 kHz square wave)
 *   - PB1 (OC1A, do9):  Primary H-bridge 50% square wave (toggles at OCR1A = BASE_TICK)
 *   - PB2 (OC1B, do10): Secondary H-bridge 50% square wave (toggles at OCR1B = BASE_TICK + phase)
 *   - Phase shift phi = (phase / 320) * 180 deg (PB2 lags PB1 -> forward 48V -> 12V power flow)
 * - ADC0 (PC0) samples Vout/4 (30k/10k divider): 12.0 V -> 3.00 V (~614 counts)
 * - Fixed-point PI loop with anti-windup regulates phase shift smoothly.
 */

#define HALF_PERIOD_TICKS  319U    /* 16 MHz / (319 + 1) = 50 kHz toggle -> 25 kHz sq wave */
#define BASE_TICK          16U     /* Nonzero base avoids skipped initial OCR1A=0 match */
#define PHASE_MIN          2U      /* ~1.1 deg minimum phase shift */
#define PHASE_MAX          150U    /* ~84.4 deg maximum phase shift */
#define PHASE_INIT         20U     /* ~11.25 deg initial phase shift */

#define TARGET_ADC         614     /* 3.00 V / 5.00 V * 1024 */

/* Q8 fixed-point PI gains */
#define KP_Q8              16      /* 0.0625 ticks/LSB */
#define KI_Q8              4       /* ~0.0156 ticks/(LSB * sample) */
#define I_MIN              ((int32_t)PHASE_MIN << 8)
#define I_MAX              ((int32_t)PHASE_MAX << 8)

static volatile uint16_t pending_phase = PHASE_INIT;

ISR(TIMER1_CAPT_vect) {
    /* Update OCR1B safely near TCNT1 wraparound (before OCR1A/OCR1B matches) */
    OCR1B = BASE_TICK + pending_phase;
}

static void dab_pwm_init(void) {
    DDRB |= (1 << PB1) | (1 << PB2);
    PORTB &= (uint8_t)~((1 << PB1) | (1 << PB2));

    TCCR1A = 0;
    TCCR1B = 0;
    TCNT1  = 0;

    ICR1  = HALF_PERIOD_TICKS;
    OCR1A = BASE_TICK;
    OCR1B = BASE_TICK + PHASE_INIT;

    /* Toggle OC1A and OC1B on compare match; Mode 12 (WGM13=1, WGM12=1) */
    TCCR1A = (1 << COM1A0) | (1 << COM1B0);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
    TIMSK1 = (1 << ICIE1);
}

static void adc_init(void) {
    /* AVcc reference (5.0V), ADC0 (PC0) */
    ADMUX  = (1 << REFS0);
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/sample) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void) {
    dab_pwm_init();
    adc_init();
    sei();

    int32_t integ = (int32_t)PHASE_INIT << 8;

    while (1) {
        int32_t sample = (int32_t)adc_read();
        int32_t error  = (int32_t)TARGET_ADC - sample;

        int32_t p_term = KP_Q8 * error;
        int32_t next_i = integ + (KI_Q8 * error);

        if (next_i > I_MAX) {
            next_i = I_MAX;
        } else if (next_i < I_MIN) {
            next_i = I_MIN;
        }

        int32_t cmd = (p_term + next_i) >> 8;

        /* Conditional-integration anti-windup */
        if (cmd > (int32_t)PHASE_MAX) {
            cmd = (int32_t)PHASE_MAX;
            if (error < 0) {
                integ = next_i;
            }
        } else if (cmd < (int32_t)PHASE_MIN) {
            cmd = (int32_t)PHASE_MIN;
            if (error > 0) {
                integ = next_i;
            }
        } else {
            integ = next_i;
        }

        cli();
        pending_phase = (uint16_t)cmd;
        sei();
    }

    return 0;
}
