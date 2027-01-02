/*
 * Example 129: Smart Motorized Window Blinds Controller
 *              (Ambient Lux Sensor + Stall-Safe H-Bridge)
 * MCU: ATmega328P @ 16 MHz
 *
 * Inputs:
 *   PC0 (ADC0, channel = 16): v_lux (ambient daylight: 1.0 V dim -> 4.0 V bright glare)
 *   PC1 (ADC1, channel = 17): v_pos (blind position:   0.0 V open -> 4.5 V closed)
 *
 * Outputs:
 *   PB0 (do8):  OPEN  command (H-bridge reverse)
 *   PB1 (do9):  CLOSE command (H-bridge forward)
 *   PB2 (do10): SHADE_ACTIVE indicator (HIGH during glare protection)
 *
 * Safety:
 *   Mutually exclusive OPEN/CLOSE outputs prevent H-bridge shoot-through.
 *   Hardware/software position limits stop the motor cleanly at target 3.80 V
 *   (or 0.20 V open) and enforce a maximum run-time stall guard.
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/* ADC thresholds (5.0 V AVcc ref, 10-bit ADC) */
#define LUX_CLOSE_THRESH    614u    /* 3.00 V bright glare -> close blinds */
#define LUX_OPEN_THRESH     410u    /* 2.00 V dim -> open blinds (hysteresis) */

#define POS_CLOSED_TARGET   778u    /* 3.80 V target closed position */
#define POS_OPEN_TARGET     41u     /* 0.20 V target open position */
#define POS_DEADBAND        8u      /* ~0.04 V stop deadband */

/* Stall-safe timeout: max consecutive drive cycles (~20 ms at ~30 us/loop) */
#define STALL_TIMEOUT_MAX   600u

static void gpio_init(void)
{
    DDRB |= (1 << PB0) | (1 << PB1) | (1 << PB2);
    PORTB &= ~((1 << PB0) | (1 << PB1) | (1 << PB2));
}

static void adc_init(void)
{
    /* AVcc reference (REFS0=1), right-adjusted */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler 16 (1 MHz ADC clock -> ~13 us per conversion) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2);
    ADCSRB = 0;

    /* Disable digital input buffers on ADC0 and ADC1 */
    DIDR0 = (1 << ADC0D) | (1 << ADC1D);
}

static uint16_t adc_read_ch(uint8_t ch)
{
    ADMUX = (uint8_t)((1 << REFS0) | (ch & 0x07u));
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
        /* wait for conversion */
    }
    return ADC;
}

static void motor_stop(void)
{
    PORTB &= ~((1 << PB0) | (1 << PB1));
}

static void motor_close(void)
{
    /* Clear OPEN before asserting CLOSE */
    PORTB = (uint8_t)((PORTB & ~(1 << PB0)) | (1 << PB1));
}

static void motor_open(void)
{
    /* Clear CLOSE before asserting OPEN */
    PORTB = (uint8_t)((PORTB & ~(1 << PB1)) | (1 << PB0));
}

int main(void)
{
    uint8_t shade_active = 0;
    uint16_t run_cycles = 0;

    gpio_init();
    adc_init();

    for (;;) {
        uint16_t lux = adc_read_ch(0u);
        uint16_t pos = adc_read_ch(1u);

        /* Hysteresis on ambient glare level */
        if (!shade_active && lux >= LUX_CLOSE_THRESH) {
            shade_active = 1;
            PORTB |= (1 << PB2); /* assert SHADE_ACTIVE */
            run_cycles = 0;
        } else if (shade_active && lux <= LUX_OPEN_THRESH) {
            shade_active = 0;
            PORTB &= ~(1 << PB2); /* clear SHADE_ACTIVE */
            run_cycles = 0;
        }

        if (shade_active) {
            if (pos + POS_DEADBAND < POS_CLOSED_TARGET && run_cycles < STALL_TIMEOUT_MAX) {
                motor_close();
                run_cycles++;
            } else {
                motor_stop();
            }
        } else {
            if (pos > POS_OPEN_TARGET + POS_DEADBAND && run_cycles < STALL_TIMEOUT_MAX) {
                motor_open();
                run_cycles++;
            } else {
                motor_stop();
            }
        }
    }

    return 0;
}
