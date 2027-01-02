/*
 * Example 108: Automatic Transfer Switch (ATS) Break-Before-Make Controller
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB0 (do8)  - SW_MAINS contactor control (HIGH = closed)
 *   PB1 (do9)  - SW_GEN contactor control (HIGH = closed)
 *   PB2 (do10) - ON_GEN status indicator (HIGH = running on generator)
 *
 * Inputs (precision rectifier + RC envelope, 0.25x scaling):
 *   PC0 (ADC0, ch 16) - Mains envelope (peak ~4.24V -> ADC ~869 at 12Vrms)
 *   PC1 (ADC1, ch 17) - Generator envelope (peak ~4.24V -> ADC ~869 at 12Vrms)
 *
 * Sequence:
 *   1. Close SW_MAINS by default, wait for Mains envelope to settle (>= 550).
 *   2. On Mains brownout/outage (ADC0 < 450, ~2.20V), immediately open SW_MAINS.
 *   3. Enforce break-before-make dead-time of 3.0 ms (>= 2 ms required).
 *   4. Verify Generator envelope healthy (ADC1 >= 500), close SW_GEN, assert ON_GEN.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#define PIN_SW_MAINS       PB0
#define PIN_SW_GEN         PB1
#define PIN_ON_GEN         PB2

#define MAINS_HEALTHY_ADC  550u   /* ~2.69V envelope -> armed */
#define MAINS_BROWNOUT_ADC 450u   /* ~2.20V envelope -> outage trip */
#define GEN_HEALTHY_ADC    500u   /* ~2.44V envelope -> generator ready */
#define DEADTIME_MS        3      /* >= 2 ms break-before-make dead-time */

typedef enum {
    STATE_MAINS_WAIT_ARM = 0,
    STATE_MAINS_ACTIVE,
    STATE_DEADTIME,
    STATE_GEN_ACTIVE
} ats_state_t;

static void gpio_init(void)
{
    DDRB |= (1u << PIN_SW_MAINS) | (1u << PIN_SW_GEN) | (1u << PIN_ON_GEN);
    /* Default: Mains contactor closed, Generator open, ON_GEN low */
    PORTB = (uint8_t)((PORTB & ~((1u << PIN_SW_GEN) | (1u << PIN_ON_GEN))) | (1u << PIN_SW_MAINS));
}

static void adc_init(void)
{
    /* AVcc (5.0V) reference, right-adjusted */
    ADMUX = (1u << REFS0);
    /* Enable ADC, prescaler 16 (1 MHz ADC clock) */
    ADCSRA = (1u << ADEN) | (1u << ADPS2);
    ADCSRB = 0u;
    /* Disable digital input buffers on ADC0 and ADC1 */
    DIDR0 = (1u << ADC0D) | (1u << ADC1D);
}

static uint16_t adc_read(uint8_t ch)
{
    ADMUX = (uint8_t)((1u << REFS0) | (ch & 0x07u));
    ADCSRA |= (1u << ADSC);
    while (ADCSRA & (1u << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void)
{
    ats_state_t state = STATE_MAINS_WAIT_ARM;

    gpio_init();
    adc_init();

    for (;;) {
        uint16_t mains_adc = adc_read(0u);
        uint16_t gen_adc = adc_read(1u);

        switch (state) {
        case STATE_MAINS_WAIT_ARM:
            if (mains_adc >= MAINS_HEALTHY_ADC) {
                state = STATE_MAINS_ACTIVE;
            }
            _delay_us(200);
            break;

        case STATE_MAINS_ACTIVE:
            if (mains_adc < MAINS_BROWNOUT_ADC) {
                /* Break mains contactor first */
                PORTB &= (uint8_t)~(1u << PIN_SW_MAINS);
                state = STATE_DEADTIME;
            } else {
                _delay_us(200);
            }
            break;

        case STATE_DEADTIME:
            /* Safe break-before-make dead-time (3.0 ms >= 2.0 ms) */
            _delay_ms(DEADTIME_MS);
            if (gen_adc >= GEN_HEALTHY_ADC) {
                PORTB |= (uint8_t)((1u << PIN_SW_GEN) | (1u << PIN_ON_GEN));
                state = STATE_GEN_ACTIVE;
            }
            break;

        case STATE_GEN_ACTIVE:
            /* Stay on generator for remainder of simulation */
            _delay_ms(1);
            break;

        default:
            state = STATE_MAINS_WAIT_ARM;
            break;
        }
    }

    return 0;
}
