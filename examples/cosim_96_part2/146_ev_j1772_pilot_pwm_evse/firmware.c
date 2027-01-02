#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * SAE J1772 EVSE Control Pilot 1 kHz PWM & Vehicle State A/B/C Handshake Controller
 * Target: ATmega328P @ 16 MHz
 *
 * - Timer1 Fast PWM Mode 14 (TOP = ICR1 = 15999) on PB1 (OC1A / do9): 1.000 kHz
 *     State A (unplugged, +12 V): 100% steady +12 V, RELAY_ON = 0
 *     State B (plugged,    +9 V):  50% PWM (30 A),   RELAY_ON = 0
 *     State C (charging,   +6 V):  50% PWM (30 A),   RELAY_ON = 1
 * - PB0 (do8): RELAY_ON AC charge contactor driver (closed ONLY in State C)
 * - ADC0 (PC0, channel=16 via avr_adc_bridge): scaled positive pilot voltage (V_cp / 4)
 *     12.0 V -> 3.00 V (614 counts), 9.0 V -> 2.25 V (461 counts), 6.0 V -> 1.50 V (307 counts)
 */

#define PWM_TOP         15999U  /* 16 MHz / (1 * (15999 + 1)) = 1.000 kHz */
#define PWM_50_PCT      8000U   /* 50% duty cycle -> 30 A J1772 pilot limit */

#define ADC_THRESH_AB   537U    /* 10.5 V / 4 / 5.0 V * 1024 */
#define ADC_THRESH_BC   384U    /*  7.5 V / 4 / 5.0 V * 1024 */
#define ADC_THRESH_CF   230U    /*  4.5 V / 4 / 5.0 V * 1024 */

/* Sample window > 1 full 1 kHz cycle (~26 us/sample * 48 = 1.25 ms) */
#define PEAK_SAMPLES    48U

static void gpio_init(void) {
    DDRB |= (1 << PB0) | (1 << PB1);
    PORTB &= ~(1 << PB0);
}

static void pwm_init(void) {
    ICR1 = PWM_TOP;
    OCR1A = PWM_TOP;    /* State A default: +12 V steady */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
}

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Enable ADC, prescaler 32 -> 500 kHz ADC clock (~26 us/sample) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS0);
}

static uint16_t adc_read_peak(void) {
    uint16_t peak = 0;
    for (uint8_t i = 0; i < PEAK_SAMPLES; i++) {
        ADCSRA |= (1 << ADSC);
        while (ADCSRA & (1 << ADSC)) {
        }
        uint16_t val = ADC;
        if (val > peak) {
            peak = val;
        }
    }
    return peak;
}

int main(void) {
    gpio_init();
    pwm_init();
    adc_init();

    while (1) {
        uint16_t peak = adc_read_peak();

        if (peak > ADC_THRESH_AB) {
            /* State A: Vehicle not connected */
            OCR1A = PWM_TOP;
            PORTB &= ~(1 << PB0);
        } else if (peak > ADC_THRESH_BC) {
            /* State B: Vehicle connected, not ready to charge */
            OCR1A = PWM_50_PCT;
            PORTB &= ~(1 << PB0);
        } else if (peak > ADC_THRESH_CF) {
            /* State C: Vehicle ready -> close AC charge relay */
            OCR1A = PWM_50_PCT;
            PORTB |= (1 << PB0);
        } else {
            /* Fault / State E: open relay safely */
            OCR1A = 0;
            PORTB &= ~(1 << PB0);
        }
    }

    return 0;
}
