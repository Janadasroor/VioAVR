/*
 * Example 35: 3-Rail FPGA/SoC Power-Up Sequencer (3.3V -> 1.8V -> 1.0V) with PGOOD Handshake
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs (PORTB):
 *   PB0 (do8)  = EN_3V3
 *   PB1 (do9)  = EN_1V8
 *   PB2 (do10) = EN_1V0
 *   PB3 (do11) = SYS_PGOOD
 *
 * ADC Inputs (AVcc = 5.0V reference):
 *   PC0 (ADC0, ch16) = V_3V3  (threshold >= 3.00V -> ADC >= 615)
 *   PC1 (ADC1, ch17) = V_1V8  (threshold >= 1.65V -> ADC >= 338)
 *   PC2 (ADC2, ch18) = V_1V0  (threshold >= 0.92V -> ADC >= 189)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

#define PIN_EN_3V3       (1u << PB0)
#define PIN_EN_1V8       (1u << PB1)
#define PIN_EN_1V0       (1u << PB2)
#define PIN_SYS_PGOOD    (1u << PB3)

#define ADC_THRESH_3V3   615u   /* 3.00V / 5.00V * 1024 = 614.4 -> 615 */
#define ADC_THRESH_1V8   338u   /* 1.65V / 5.00V * 1024 = 337.9 -> 338 */
#define ADC_THRESH_1V0   189u   /* 0.92V / 5.00V * 1024 = 188.4 -> 189 */

static void io_init(void)
{
    DDRB = (uint8_t)(PIN_EN_3V3 | PIN_EN_1V8 | PIN_EN_1V0 | PIN_SYS_PGOOD);
    PORTB = 0x00u;
}

static void adc_init(void)
{
    ADMUX = (1u << REFS0);
    ADCSRA = (1u << ADEN) | (1u << ADPS2); /* prescaler 16 -> 1 MHz ADC clock */
    ADCSRB = 0x00u;
    DIDR0 = (1u << ADC0D) | (1u << ADC1D) | (1u << ADC2D);
}

static uint16_t adc_read(uint8_t ch)
{
    ADMUX = (uint8_t)((1u << REFS0) | (ch & 0x0Fu));
    ADCSRA |= (1u << ADSC);
    while (ADCSRA & (1u << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static void wait_rail_above(uint8_t ch, uint16_t threshold)
{
    while (adc_read(ch) < threshold) {
        /* poll rail voltage until power-good threshold is crossed */
    }
}

int main(void)
{
    io_init();
    adc_init();

    /* Step 1: Enable 3.3V rail, wait until >= 3.00V + 1 ms margin */
    PORTB |= PIN_EN_3V3;
    wait_rail_above(0u, ADC_THRESH_3V3);
    _delay_ms(1);

    /* Step 2: Enable 1.8V rail, wait until >= 1.65V + 1 ms margin */
    PORTB |= PIN_EN_1V8;
    wait_rail_above(1u, ADC_THRESH_1V8);
    _delay_ms(1);

    /* Step 3: Enable 1.0V rail, wait until >= 0.92V then assert SYS_PGOOD */
    PORTB |= PIN_EN_1V0;
    wait_rail_above(2u, ADC_THRESH_1V0);
    PORTB |= PIN_SYS_PGOOD;

    /* Idle monitoring loop */
    for (;;) {
        uint16_t v3 = adc_read(0u);
        uint16_t v18 = adc_read(1u);
        uint16_t v10 = adc_read(2u);
        if (v3 >= ADC_THRESH_3V3 && v18 >= ADC_THRESH_1V8 && v10 >= ADC_THRESH_1V0) {
            PORTB |= PIN_SYS_PGOOD;
        } else {
            PORTB &= (uint8_t)~PIN_SYS_PGOOD;
        }
    }

    return 0;
}
