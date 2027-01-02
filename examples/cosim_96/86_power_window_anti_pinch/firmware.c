#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Automotive Power Window H-Bridge Controller with Anti-Pinch Auto-Reverse
 *
 * Outputs:
 *   PB0 (do8):  UP command (closing window)
 *   PB1 (do9):  DOWN command (auto-reverse opening)
 *   PB2 (do10): PINCH_TRIP indicator (latched HIGH on anti-pinch event)
 *
 * Input:
 *   ADC0 (PC0, channel 16): Low-side 0.2 ohm current shunt (AVcc = 5.0 V)
 *     4.0 A * 0.2 ohm = 0.80 V -> ADC = 164 counts
 *
 * Timing (Timer0 CTC @ 100 us tick):
 *   - 2.0 ms (20 ticks) startup inrush blanking window while closing UP
 *   - Pinch detected when ADC > 164 (> 4.0 A)
 *   - Reverses to DOWN (PB0=0, PB1=1) and asserts PINCH_TRIP (PB2=1) for 3.0 ms
 *   - Stops motor after 3.0 ms reverse (PINCH_TRIP remains latched)
 */

#define PINCH_ADC_THRESH    164U    /* 4.0 A across 0.2 ohm = 0.80 V */
#define BLANK_TICKS         40U     /* 4.0 ms startup inrush blanking */
#define REVERSE_TICKS       30U     /* 3.0 ms auto-reverse duration */

enum {
    STATE_CLOSING = 0,
    STATE_REVERSING = 1,
    STATE_STOPPED = 2
};

static void adc_init(void)
{
    ADMUX = (1U << REFS0);                              /* AVcc ref, ADC0 */
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS0); /* /32 = 500 kHz */
}

static uint16_t adc_read(void)
{
    ADCSRA |= (1U << ADSC);
    while (ADCSRA & (1U << ADSC)) {
        /* wait */
    }
    return ADC;
}

static void timer0_init_100us(void)
{
    TCCR0A = (1U << WGM01);
    OCR0A = 24U;                            /* (16 MHz / 64) / 25 = 10 kHz (100 us) */
    TCNT0 = 0U;
    TIFR0 = (1U << OCF0A);
    TCCR0B = (1U << CS01) | (1U << CS00);   /* prescaler = 64 */
}

int main(void)
{
    DDRB |= (1U << PB0) | (1U << PB1) | (1U << PB2);
    PORTB = (1U << PB0);   /* Start closing UP, DOWN=0, PINCH_TRIP=0 */

    adc_init();
    timer0_init_100us();

    uint8_t state = STATE_CLOSING;
    uint16_t ticks = 0U;

    for (;;) {
        while ((TIFR0 & (1U << OCF0A)) == 0U) {
            /* wait for 100 us tick */
        }
        TIFR0 = (1U << OCF0A);

        uint16_t curr_adc = adc_read();
        ticks++;

        if (state == STATE_CLOSING) {
            if ((ticks >= BLANK_TICKS) && (curr_adc > PINCH_ADC_THRESH)) {
                /* Anti-pinch trip: reverse to DOWN and assert PINCH_TRIP */
                PORTB = (1U << PB1) | (1U << PB2);
                state = STATE_REVERSING;
                ticks = 0U;
            }
        } else if (state == STATE_REVERSING) {
            if (ticks >= REVERSE_TICKS) {
                /* Relief complete: stop motor, keep PINCH_TRIP latched */
                PORTB = (1U << PB2);
                state = STATE_STOPPED;
            }
        }
    }
}
