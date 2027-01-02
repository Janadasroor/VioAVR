/*
 * Example 145: EV High-Voltage Battery Precharge & Main Contactor Sequencer
 *              (Inrush-Safe 400 V DC-Link Bus)
 * MCU: ATmega328P @ 16 MHz
 *
 * Outputs:
 *   PB0 (do8):  SW_PRE   (Precharge contactor in series with R_pre = 47 ohm)
 *   PB1 (do9):  SW_MAIN  (Main contactor, Ron = 0.05 ohm)
 *   PB2 (do10): HV_READY (HIGH once main contactor is closed and precharge opens)
 *
 * Input:
 *   PC0 (ADC0, channel = 16): V_bus / 100.0 (400 V -> 4.00 V, 360 V -> 3.60 V)
 *
 * Sequence:
 *   1. Short 200 us safe-startup delay (all contactors open).
 *   2. Close SW_PRE to bound inrush current through R_pre = 47 ohm (~8.5 A peak).
 *   3. Monitor ADC0 until V_bus >= 360 V (90% of 400 V pack -> ADC >= 737).
 *   4. Close SW_MAIN, wait 200 us make-before-break overlap.
 *   5. Open SW_PRE and assert HV_READY.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/* 90% of 400 V = 360 V -> Vfb = 3.60 V -> 3.60 / 5.00 * 1024 = 737 */
#define ADC_PRECHARGE_DONE  737u

static void gpio_init(void)
{
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2);
    PORTB &= ~((1 << PB0) | (1 << PB1) | (1 << PB2));
}

static void adc_init(void)
{
    /* AVcc reference (REFS0=1), right-adjusted, channel 0 (PC0/ADC0) */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 16 (1 MHz ADC clock -> ~13 us per conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2);
    ADCSRB = 0;

    /* Disable digital input buffer on ADC0 */
    DIDR0 = (1 << ADC0D);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void)
{
    gpio_init();
    adc_init();

    /* Brief safe-startup check with all contactors open */
    _delay_us(200);

    /* Step 1: Close precharge contactor (SW_PRE = 1) */
    PORTB |= (1 << PB0);

    /* Step 2: Poll V_bus/100 until >= 360 V (90% of 400 V pack) */
    while (adc_read_ch0() < ADC_PRECHARGE_DONE) {
        /* wait for DC-link capacitor precharge */
    }

    /* Step 3: Close main contactor (SW_MAIN = 1) with make-before-break overlap */
    PORTB |= (1 << PB1);
    _delay_us(200);

    /* Step 4: Open precharge contactor (SW_PRE = 0) and assert HV_READY */
    PORTB = (uint8_t)((PORTB & ~(1 << PB0)) | (1 << PB2));

    for (;;) {
        /* Hold HV_READY active */
    }

    return 0;
}
