/*
 * Example 140: OOK / ASK RF Carrier Transmitter & Diode Envelope Receiver
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB1 (OC1A, do9) - 100 kHz Timer1 carrier gated by OOK pattern 10110010 (1 ms/bit)
 *   PB0 (do8)       - RX_DATA reconstructed baseband output
 *
 * Input:
 *   PC0 (ADC0, ch 16) - Schottky diode envelope detector output (v_env)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PIN_RX_DATA        PB0
#define PIN_TX_CARRIER     PB1

#define PWM_TOP            159u   /* 16 MHz / (1 * (159 + 1)) = 100 kHz */
#define PWM_DUTY_50        80u    /* 50% carrier duty */
#define PWM_OFF            0u     /* Carrier OFF (OOK space) */

#define CYCLES_PER_BIT     100u   /* 100 cycles @ 100 kHz = 1.0 ms/bit */
#define TX_PATTERN         0xB2u  /* MSB-first: 10110010 */
#define TX_BITS            8u

#define SLICE_HYST         20u

static void gpio_init(void)
{
    DDRB |= (1u << PIN_RX_DATA) | (1u << PIN_TX_CARRIER);
    PORTB &= (uint8_t)~(1u << PIN_RX_DATA);
}

static void timer1_carrier_init(void)
{
    /* Fast PWM mode 14: WGM13:0 = 1110, TOP = ICR1, non-inverting OC1A */
    TCCR1A = (1u << COM1A1) | (1u << WGM11);
    TCCR1B = (1u << WGM13) | (1u << WGM12) | (1u << CS10);
    ICR1 = PWM_TOP;
    OCR1A = PWM_DUTY_50; /* Bit 0 is '1' */
}

static void adc_init(void)
{
    /* AVcc (5.0V) reference, right-adjusted, channel 0 (PC0/ADC0) */
    ADMUX = (1u << REFS0);
    /* Enable ADC, prescaler 16 (1 MHz ADC clock) */
    ADCSRA = (1u << ADEN) | (1u << ADPS2);
    ADCSRB = 0u;
    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1u << ADC0D);
}

int main(void)
{
    uint8_t bit_idx = 0u;
    uint8_t cyc_cnt = 0u;
    uint8_t rx_state = 0u;
    uint8_t adc_busy = 0u;
    uint16_t env_max = 450u;
    uint16_t env_min = 40u;

    gpio_init();
    adc_init();
    timer1_carrier_init();

    /* Kick off first ADC conversion */
    ADCSRA |= (1u << ADSC);
    adc_busy = 1u;

    for (;;) {
        /* Synchronize to 100 kHz Timer1 period (10 us) */
        while (!(TIFR1 & (1u << TOV1))) {
            /* wait for carrier cycle */
        }
        TIFR1 = (1u << TOV1);

        /* Advance OOK TX bit pattern every 1.0 ms (100 cycles) */
        if (++cyc_cnt >= CYCLES_PER_BIT) {
            cyc_cnt = 0u;
            bit_idx = (uint8_t)((bit_idx + 1u) % TX_BITS);
        }

        uint8_t tx_bit = (uint8_t)((TX_PATTERN >> (7u - bit_idx)) & 1u);
        OCR1A = tx_bit ? PWM_DUTY_50 : PWM_OFF;

        /* Non-blocking envelope sampling: never miss a 10 us Timer1 tick */
        if (adc_busy && !(ADCSRA & (1u << ADSC))) {
            uint16_t env_adc = ADC;

            /* Adaptive peak/trough envelope tracking */
            if (env_adc > env_max) {
                env_max = env_adc;
            }
            if (env_adc < env_min) {
                env_min = env_adc;
            }

            uint16_t thresh = (uint16_t)((env_max + env_min) >> 1u);

            if (!rx_state && (env_adc > (uint16_t)(thresh + SLICE_HYST))) {
                rx_state = 1u;
                PORTB |= (1u << PIN_RX_DATA);
            } else if (rx_state && (env_adc < (uint16_t)(thresh > SLICE_HYST ? thresh - SLICE_HYST : 0u))) {
                rx_state = 0u;
                PORTB &= (uint8_t)~(1u << PIN_RX_DATA);
            }

            /* Start next conversion */
            ADCSRA |= (1u << ADSC);
        }
    }

    return 0;
}
