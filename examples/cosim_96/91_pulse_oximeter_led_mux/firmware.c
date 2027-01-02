#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

/*
 * Example 91: SpO2 Pulse Oximeter Time-Division Red (660nm) & IR (940nm) LED Mux + TIA
 * MCU: ATmega328P @ 16 MHz
 *
 * Pin mapping:
 *   PB0 (do8)       : Red LED (660 nm) enable
 *   PB1 (do9)       : IR LED (940 nm) enable
 *   PB2 (do10/OC1B) : Ratio PWM DAC output (0..2.0 Red/IR -> 0..5.0 V)
 *   PB3 (do11)      : VALID output (high after first demultiplexed frame)
 *   PC0 (ADC0/ch16) : Photodiode TIA receiver output
 *
 * Slot timing (Timer1 Fast PWM @ 62.5 kHz, 16 us/overflow, 31 overflows = 0.496 ms/slot):
 *   Slot 0 : Red ON   (sample at tick 25)
 *   Slot 1 : Dark     (sample at tick 25)
 *   Slot 2 : IR ON    (sample at tick 25)
 *   Slot 3 : Dark     (sample at tick 25 -> compute ambient-subtracted Red/IR ratio)
 */

#define SLOT_TICKS      31U   /* ~0.5 ms per slot */
#define SAMPLE_TICK     22U   /* ~352 us into slot, well after 22 us TIA settling */

static volatile uint8_t tick_cnt = 0;
static volatile uint8_t sample_req = 0;
static volatile uint8_t slot_done = 0;

ISR(TIMER1_OVF_vect)
{
    tick_cnt++;
    if (tick_cnt == SAMPLE_TICK) {
        sample_req = 1;
    } else if (tick_cnt >= SLOT_TICKS) {
        tick_cnt = 0;
        slot_done = 1;
    }
}

static void adc_init(void)
{
    ADMUX = (1 << REFS0); /* AVcc reference, ADC0 */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1); /* prescaler 64 -> 250 kHz */
}

static uint16_t adc_read0(void)
{
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    return ADC;
}

static void set_leds(uint8_t slot)
{
    uint8_t pb = PORTB & (uint8_t)~((1 << PB0) | (1 << PB1));
    if (slot == 0) {
        pb |= (1 << PB0); /* Red ON */
    } else if (slot == 2) {
        pb |= (1 << PB1); /* IR ON */
    }
    PORTB = pb;
}

int main(void)
{
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2) | (1 << PB3);
    PORTB &= (uint8_t)~((1 << PB0) | (1 << PB1) | (1 << PB2) | (1 << PB3));

    adc_init();

    /* Timer1 Fast PWM mode 14 (TOP = ICR1 = 255 -> 62.5 kHz) on OC1B (PB2) */
    ICR1 = 255;
    OCR1B = 0;
    TCCR1A = (1 << COM1B1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
    TIMSK1 = (1 << TOIE1);

    uint8_t slot = 0;
    uint16_t adc_red = 0;
    uint16_t adc_ir = 0;
    uint16_t adc_dark1 = 0;
    uint16_t adc_dark2 = 0;

    set_leds(slot);
    sei();

    while (1) {
        if (sample_req) {
            sample_req = 0;
            uint16_t val = adc_read0();
            if (slot == 0) {
                adc_red = val;
            } else if (slot == 1) {
                adc_dark1 = val;
            } else if (slot == 2) {
                adc_ir = val;
            } else {
                adc_dark2 = val;
            }
        }

        if (slot_done) {
            slot_done = 0;
            if (slot == 3) {
                /* Average dark samples and subtract ambient from Red & IR */
                uint16_t dark_avg = (adc_dark1 + adc_dark2) >> 1;
                uint16_t red_net = (adc_red > dark_avg) ? (adc_red - dark_avg) : 0;
                uint16_t ir_net = (adc_ir > dark_avg) ? (adc_ir - dark_avg) : 1;

                /* Map Red/IR ratio [0.0..2.0] to PWM duty [0..255] -> 2.5 V per unit ratio */
                uint32_t duty = ((uint32_t)red_net * 128UL) / (uint32_t)ir_net;
                if (duty > 255UL) {
                    duty = 255UL;
                }
                OCR1B = (uint8_t)duty;
                PORTB |= (1 << PB3); /* Assert VALID */
            }

            slot = (uint8_t)((slot + 1) & 3U);
            set_leds(slot);
        }
    }
}
