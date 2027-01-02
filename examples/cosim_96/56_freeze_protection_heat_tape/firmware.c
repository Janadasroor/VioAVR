/*
 * Pipe Freeze-Protection Heat-Tape Controller with Broken-Sensor Failsafe
 * Target: ATmega328P @ 16 MHz
 *
 * - TMP36-style sensor on ADC0 (PC0, channel=16, AVCC=5.0V):
 *     V_sens = 0.50V + 10 mV/C * T_pipe
 * - Bang-bang hysteresis control driving 24V heat-tape relay on PB0 (do8):
 *     T_pipe < 3.0C (ADC < 109) -> Heat tape ON
 *     T_pipe > 6.0C (ADC > 115) -> Heat tape OFF
 * - Broken-sensor failsafe (open/short-low < 0.10V or short-high > 2.00V):
 *     Force heat tape ON and assert fault LED on PB1 (do9)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#define ADC_HEAT_ON     109U     /* 0.53V (3.0C) on 5.0V AVCC */
#define ADC_HEAT_OFF    115U     /* 0.56V (6.0C) on 5.0V AVCC */

/* Out-of-range sensor fault limits */
#define ADC_FAULT_LOW   20U      /* < 0.10V (disconnected / shorted to GND) */
#define ADC_FAULT_HIGH  409U     /* > 2.00V (shorted high / > 150C) */

static volatile uint8_t heater_on = 0U;

ISR(ADC_vect)
{
    uint16_t adc_val = ADC;

    if ((adc_val < ADC_FAULT_LOW) || (adc_val > ADC_FAULT_HIGH)) {
        /* Broken-sensor failsafe: force heat tape ON and flag fault */
        heater_on = 1U;
        PORTB |= (uint8_t)((1U << PB0) | (1U << PB1));
    } else {
        /* Clear sensor fault indicator */
        PORTB &= (uint8_t)~(1U << PB1);

        if (adc_val < ADC_HEAT_ON) {
            heater_on = 1U;
            PORTB |= (1U << PB0);
        } else if (adc_val > ADC_HEAT_OFF) {
            heater_on = 0U;
            PORTB &= (uint8_t)~(1U << PB0);
        }
    }

    ADCSRA |= (1U << ADSC);
}

static void io_init(void)
{
    /* PB0 = heat-tape relay driver, PB1 = sensor-fault LED */
    DDRB |= (1U << PB0) | (1U << PB1);
    PORTB &= (uint8_t)~((1U << PB0) | (1U << PB1));
}

static void adc_init(void)
{
    ADMUX  = (1U << REFS0);            /* AVCC ref (5.0V), ADC0 */
    DIDR0  = (1U << ADC0D);
    /* Prescaler = 64 (250 kHz -> ~52 us/sample) */
    ADCSRA = (1U << ADEN) | (1U << ADIE) | (1U << ADPS2) | (1U << ADPS1);
    ADCSRA |= (1U << ADSC);
}

int main(void)
{
    io_init();
    adc_init();
    sei();

    for (;;) {
        /* Control runs in ADC_vect ISR */
    }
}
