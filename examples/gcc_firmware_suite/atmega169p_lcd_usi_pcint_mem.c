#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <avr/eeprom.h>
#include <stdint.h>

/* Status bits in GPIOR1 */
#define PASS_PROGMEM (1U << 0)
#define PASS_FB      (1U << 1)
#define PASS_EEPROM  (1U << 2)
#define PASS_LCD     (1U << 3)
#define PASS_USI     (1U << 4)
#define PASS_PCINT   (1U << 5)

static const uint8_t PROGMEM kFont[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

static uint8_t EEMEM g_ee_disp[4];
static uint8_t g_framebuffer[20];

int main(void) {
    uint8_t pass = 0U;
    uint8_t csum = 0U;

    GPIOR0 = 0x00U;
    GPIOR1 = 0x00U;
    GPIOR2 = 0x00U;

    /* PROGMEM font lookup + SRAM framebuffer build */
    for (uint8_t i = 0; i < 10U; ++i) {
        uint8_t g = pgm_read_byte(&kFont[i]);
        g_framebuffer[i] = g;
        g_framebuffer[10U + i] = (uint8_t)~g;
        csum ^= g;
    }
    if (g_framebuffer[0] == 0x3FU && g_framebuffer[8] == 0x7FU) {
        pass |= PASS_PROGMEM;
    }
    if (g_framebuffer[10] == (uint8_t)~0x3FU) {
        pass |= PASS_FB;
    }

    /* EEPROM display config */
    static const uint8_t dcfg[4] = {0x0F, 0x80, 0x04, 0x22};
    uint8_t dcfg_rd[4] = {0};
    eeprom_write_block(dcfg, g_ee_disp, 4U);
    eeprom_read_block(dcfg_rd, g_ee_disp, 4U);
    if (dcfg_rd[0] == 0x0FU && dcfg_rd[3] == 0x22U) {
        pass |= PASS_EEPROM;
    }

    /* LCD Controller setup + LCDDR0..19 write */
    LCDCCR = dcfg_rd[0];
    LCDFRR = 0x00U;
    LCDCRB = (1U << LCDCS) | (1U << LCDMUX1) | (1U << LCDMUX0) | (1U << LCDPM2);
    LCDCRA = (1U << LCDEN);
    volatile uint8_t *lcddr = &LCDDR0;
    for (uint8_t i = 0; i < 20U; ++i) {
        lcddr[i] = g_framebuffer[i];
    }
    uint8_t lcd_ok = 1U;
    for (uint8_t i = 0; i < 20U; ++i) {
        if (lcddr[i] != g_framebuffer[i]) {
            lcd_ok = 0U;
            break;
        }
    }
    if (lcd_ok && (LCDCRA & (1U << LCDEN))) {
        pass |= PASS_LCD;
    }

    /* USI 3-wire shift register */
    USIDR = 0x5AU;
    USICR = (1U << USIWM0) | (1U << USICS1) | (1U << USICLK);
    for (uint8_t i = 0; i < 8U; ++i) {
        USICR |= (1U << USITC);
        USICR |= (1U << USITC);
    }
    if (USICR & (1U << USIWM0)) {
        pass |= PASS_USI;
    }

    /* PCINT0 mask setup */
    PCMSK0 = 0x33U;
    EIMSK = (1U << PCIE0);
    if (PCMSK0 == 0x33U) {
        pass |= PASS_PCINT;
    }

    cli();
    GPIOR1 = pass;
    GPIOR2 = csum;
    GPIOR0 = 0xA5U;
    for (;;) {
    }
}
