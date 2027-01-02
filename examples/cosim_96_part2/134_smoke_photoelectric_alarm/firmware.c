#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/*
 * Photoelectric Smoke Detector (Pulsed IR LED + 3.2 kHz Piezo Horn)
 * ATmega328P @ 16 MHz
 *
 * - PB0 (do8)  : Pulsed IR emitter LED inside optical smoke chamber
 * - PB1 (OC1A, do9) : 3.2 kHz piezo horn driver (Timer1 CTC toggle mode)
 * - PB2 (do10) : Latched ALARM_OUT status indicator
 * - ADC0 (PC0, channel=16) : Photodiode TIA output (v_photo)
 *
 * Performs ambient-subtracted synchronous sampling (V_on - V_off) every ~2 ms.
 * Requires 2 consecutive smoke detections (delta > ~1.46V) to trigger alarm.
 */

#define SMOKE_THRESH_ADC   300U    /* ~1.46 V @ 5.0 V AVcc */
#define CONFIRM_COUNT      2U      /* 2 consecutive detections required */
#define BUZZER_OCR1A       2499U   /* 16 MHz / (2 * (2499 + 1)) = 3200.0 Hz */

static void adc_init(void) {
    ADMUX = (1 << REFS0);
    /* Prescaler 64 -> 250 kHz ADC clock (~52 us/conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static void alarm_buzzer_on(void) {
    /* Latch ALARM_OUT (PB2) HIGH */
    PORTB |= (1 << PB2);

    /* Timer1 CTC mode (WGM12=1), toggle OC1A (PB1) on compare match */
    OCR1A = BUZZER_OCR1A;
    TCCR1A = (1 << COM1A0);
    TCCR1B = (1 << WGM12) | (1 << CS10);
}

int main(void) {
    uint8_t confirm_cnt = 0U;
    uint8_t alarm_active = 0U;

    /* PB0 (IR_LED), PB1 (BUZZER), PB2 (ALARM_OUT) as outputs, all LOW */
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2);
    PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1) | (1 << PB2));

    adc_init();

    while (1) {
        /* 1. Ambient sample with IR LED OFF */
        uint16_t v_off = adc_read();

        /* 2. Turn IR LED ON, allow optical chamber & TIA to settle */
        PORTB |= (1 << PB0);
        _delay_us(120);

        /* 3. Illuminated sample with IR LED ON */
        uint16_t v_on = adc_read();

        /* 4. Turn IR LED OFF */
        PORTB &= (uint8_t)~(1 << PB0);

        /* 5. Ambient-subtracted synchronous difference */
        uint16_t diff = (v_on > v_off) ? (v_on - v_off) : 0U;

        if (!alarm_active) {
            if (diff > SMOKE_THRESH_ADC) {
                confirm_cnt++;
                if (confirm_cnt >= CONFIRM_COUNT) {
                    alarm_active = 1U;
                    alarm_buzzer_on();
                }
            } else {
                confirm_cnt = 0U;
            }
        }

        /* ~2 ms chamber sampling period */
        _delay_us(1800);
    }

    return 0;
}
