/*
 * Example 51: NTC Thermistor Bang-Bang Thermostat with Hysteresis
 * MCU: ATmega328P @ 16 MHz
 *
 * Output:
 *   PB0 (do8)  = Relay heater drive (HIGH = ON, LOW = OFF)
 *
 * Input (5V divider: 10k pull-up + 10k NTC B=3950 to GND):
 *   PC0 (ADC0, ch16) = V_ntc
 *     T = 55 degC -> R_ntc ~= 2977 ohm -> V_ntc ~= 1.147V -> ADC ~= 235
 *     T = 65 degC -> R_ntc ~= 2086 ohm -> V_ntc ~= 0.863V -> ADC ~= 177
 *
 * Control (10 degC hysteresis band):
 *   ADC >= 235 (T <= 55 degC) -> Heater ON
 *   ADC <= 177 (T >= 65 degC) -> Heater OFF
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PIN_HEATER       (1u << PB0)

#define ADC_ON_LOW_TEMP  235u   /* <= 55 degC (higher NTC resistance -> higher voltage) */
#define ADC_OFF_HI_TEMP  177u   /* >= 65 degC (lower NTC resistance  -> lower voltage)  */

static void io_init(void)
{
    DDRB |= PIN_HEATER;
    PORTB &= (uint8_t)~PIN_HEATER;
}

static void adc_init(void)
{
    ADMUX = (1u << REFS0);                 /* AVcc (5.0V) reference, channel 0 */
    ADCSRA = (1u << ADEN) | (1u << ADPS2); /* prescaler 16 -> 1 MHz ADC clock  */
    ADCSRB = 0x00u;
    DIDR0 = (1u << ADC0D);
}

static uint16_t adc_read_ch0(void)
{
    ADCSRA |= (1u << ADSC);
    while (ADCSRA & (1u << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

int main(void)
{
    uint8_t heater_on = 0u;

    io_init();
    adc_init();

    for (;;) {
        uint16_t adc = adc_read_ch0();

        if (!heater_on && (adc >= ADC_ON_LOW_TEMP)) {
            heater_on = 1u;
            PORTB |= PIN_HEATER;
        } else if (heater_on && (adc <= ADC_OFF_HI_TEMP)) {
            heater_on = 0u;
            PORTB &= (uint8_t)~PIN_HEATER;
        }
    }

    return 0;
}
