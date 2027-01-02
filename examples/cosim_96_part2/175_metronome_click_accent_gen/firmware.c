/*
 * Digital Precision Metronome (4/4 Downbeat Accent & Woodblock Click Synthesizer)
 * VioAVR + VioMATRIXC Co-Simulation Example 175 (ATmega328P @ 16 MHz)
 *
 * Features:
 *   - Timer1 CTC tick @ 10.0 kHz (100 us per tick, prescaler = 8, OCR1A = 199)
 *   - ADC0 (PC0, channel=16): tempo potentiometer v_bpm sets beat interval
 *       At v_bpm = 2.50 V (512 counts): 40 ticks = 4.00 ms / beat (full 4/4 bar = 16 ms)
 *   - PB0 (do8): 200 us excitation pulse into 2.0 kHz high woodblock RLC (Beat 1 Accent)
 *   - PB1 (do9): 400 us excitation pulse into 1.0 kHz low woodblock RLC (Beats 2-4)
 *   - PB2 (do10): BEAT1_LED pulsed high for 1.0 ms on every Measure Downbeat (Beat 1)
 */
#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

static volatile uint8_t tick_flag = 0U;

ISR(TIMER1_COMPA_vect) {
    tick_flag = 1U;
}

static void hw_init(void) {
    /* PB0 (HI_WOOD, do8), PB1 (LO_WOOD, do9), PB2 (BEAT1_LED, do10) as outputs */
    DDRB  = (uint8_t)((1U << PB0) | (1U << PB1) | (1U << PB2));
    PORTB = 0U;

    /* Timer1 CTC Mode 4: OCR1A = 199, prescaler = 8 -> 16 MHz / (8 * 200) = 10.0 kHz */
    TCCR1A = 0U;
    TCCR1B = (uint8_t)((1U << WGM12) | (1U << CS11));
    OCR1A  = 199U;
    TIMSK1 = (uint8_t)(1U << OCIE1A);

    /* ADC0 (PC0): AVcc ref (5.0V), prescaler = 32 (500 kHz ADC clock -> ~26 us/sample) */
    ADMUX  = (uint8_t)(1U << REFS0);
    ADCSRA = (uint8_t)((1U << ADEN) | (1U << ADPS2) | (1U << ADPS0));
}

static uint16_t adc_read_ch0(void) {
    ADMUX = (uint8_t)(1U << REFS0);
    ADCSRA |= (uint8_t)(1U << ADSC);
    while (ADCSRA & (uint8_t)(1U << ADSC)) {
    }
    return ADC;
}

int main(void) {
    uint8_t  beat_idx   = 0U;   /* 0 = Beat 1 (Accent), 1..3 = Beats 2..4 */
    uint16_t tick_in_bt = 0U;
    uint16_t beat_ticks = 40U;  /* Updated from ADC0 v_bpm */
    uint8_t  hi_pulse   = 0U;
    uint8_t  lo_pulse   = 0U;
    uint8_t  led_pulse  = 0U;

    hw_init();
    sei();

    /* Trigger initial Beat 1 downbeat cleanly on startup */
    hi_pulse  = 2U;   /* 200 us excitation (~1/2 cycle of 2.0 kHz) */
    led_pulse = 10U;  /* 1.0 ms BEAT1_LED indicator pulse */

    for (;;) {
        if (tick_flag) {
            tick_flag = 0U;

            /* Sample tempo pot and scale to 20..60 ticks (2.0..6.0 ms/beat) */
            uint16_t bpm_adc = adc_read_ch0();
            beat_ticks = (uint16_t)(20U + (((uint32_t)bpm_adc * 40UL) >> 10));

            uint8_t out = 0U;
            if (hi_pulse > 0U) {
                out |= (uint8_t)(1U << PB0);
                hi_pulse--;
            }
            if (lo_pulse > 0U) {
                out |= (uint8_t)(1U << PB1);
                lo_pulse--;
            }
            if (led_pulse > 0U) {
                out |= (uint8_t)(1U << PB2);
                led_pulse--;
            }
            PORTB = out;

            tick_in_bt++;
            if (tick_in_bt >= beat_ticks) {
                tick_in_bt = 0U;
                beat_idx = (uint8_t)((beat_idx + 1U) & 0x03U);
                if (beat_idx == 0U) {
                    hi_pulse  = 2U;
                    led_pulse = 10U;
                } else {
                    lo_pulse  = 4U;  /* 400 us excitation (~1/2 cycle of 1.0 kHz) */
                }
            }
        }
    }

    return 0;
}
