#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <avr/eeprom.h>
#include <stdint.h>

/* Status bits in GPIOR1 */
#define PASS_PROGMEM (1U << 0)
#define PASS_FILTER  (1U << 1)
#define PASS_EEPROM  (1U << 2)
#define PASS_EUSART  (1U << 3)
#define PASS_PSC     (1U << 4)
#define PASS_DAC     (1U << 5)
#define PASS_AMP     (1U << 6)
#define PASS_AC      (1U << 7)

static const uint16_t PROGMEM kWave[8] = {
    0U, 146U, 512U, 878U, 1023U, 878U, 512U, 146U
};

static uint8_t EEMEM g_ee_cal[4];
static uint16_t g_filter_buf[8];

int main(void) {
    uint8_t pass = 0U;
    uint8_t csum = 0U;

    GPIOR0 = 0x00U;
    GPIOR1 = 0x00U;
    GPIOR2 = 0x00U;

    /* PROGMEM waveform table + SRAM filter buffer */
    for (uint8_t i = 0; i < 8U; ++i) {
        uint16_t s = pgm_read_word(&kWave[i]);
        g_filter_buf[i] = (uint16_t)(s >> 1);
        csum ^= (uint8_t)(s & 0xFFU);
    }
    if (pgm_read_word(&kWave[4]) == 1023U) {
        pass |= PASS_PROGMEM;
    }
    if (g_filter_buf[2] == 256U && g_filter_buf[4] == 511U) {
        pass |= PASS_FILTER;
    }

    /* EEPROM calibration storage */
    static const uint8_t cal_in[4] = {0x12, 0x34, 0x56, 0x78};
    uint8_t cal_out[4] = {0};
    eeprom_write_block(cal_in, g_ee_cal, 4U);
    eeprom_read_block(cal_out, g_ee_cal, 4U);
    if (cal_out[0] == 0x12U && cal_out[3] == 0x78U) {
        pass |= PASS_EEPROM;
    }

    /* EUSART / USART0 TX frame */
    MUBRRL = 103U;
    MUBRRH = 0U;
    UCSRB = (1U << TXEN);
    UCSRC = (1U << UCSZ1) | (1U << UCSZ0);
    static const char msg[] = "PWM316";
    for (uint8_t i = 0; msg[i] != '\0'; ++i) {
        while (!(UCSRA & (1U << UDRE))) {
        }
        UDR = (uint8_t)msg[i];
    }
    pass |= PASS_EUSART;

    /* PSC0 Centered PWM with deadtime */
    OCR0SA = 50U;
    OCR0RA = 150U;
    OCR0SB = 200U;
    OCR0RB = 300U;
    PCNF0 = (1U << PMODE01); /* Centered mode */
    PSOC0 = (1U << POEN0A) | (1U << POEN0B);
    PCTL0 = (1U << PRUN0);
    for (volatile uint16_t d = 0; d < 100U; ++d) {
    }
    if ((PCTL0 & (1U << PRUN0)) != 0U && OCR0RA == 150U) {
        pass |= PASS_PSC;
    }

    /* 10-bit DAC (half scale = 512) */
    DACON = (1U << DAEN) | (1U << DAOE);
    DACL = (uint8_t)(512U & 0xFFU);
    DACH = (uint8_t)((512U >> 8) & 0x03U);
    if (DACON == ((1U << DAEN) | (1U << DAOE)) && DACH == 2U) {
        pass |= PASS_DAC;
    }

    /* Differential Amplifier AMP0 (enable + gain 10x) */
    AMP0CSR = (1U << AMP0EN) | (1U << AMP0G0);
    if ((AMP0CSR & (1U << AMP0EN)) != 0U) {
        pass |= PASS_AMP;
    }

    /* Analog Comparator AC0 */
    AC0CON = (1U << AC0EN);
    if ((AC0CON & (1U << AC0EN)) != 0U) {
        pass |= PASS_AC;
    }

    cli();
    GPIOR1 = pass;
    GPIOR2 = csum;
    GPIOR0 = 0xA5U;
    for (;;) {
    }
}
