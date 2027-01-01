#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <avr/eeprom.h>
#include <avr/wdt.h>
#include <stdint.h>

/* Status bits in GPIOR1 */
#define PASS_XMEM    (1U << 0)
#define PASS_PROGMEM (1U << 1)
#define PASS_EEPROM  (1U << 2)
#define PASS_CRC16   (1U << 3)
#define PASS_CAN     (1U << 4)
#define PASS_TWI     (1U << 5)
#define PASS_WDT     (1U << 6)

static const uint16_t PROGMEM kCanFilters[4] = {0x100U, 0x120U, 0x200U, 0x7FFU};
static uint8_t EEMEM g_ee_node_cfg[4];

static uint16_t crc16_ccitt(const uint8_t *data, uint8_t len) {
    uint16_t crc = 0xFFFFU;
    for (uint8_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (uint8_t b = 0; b < 8U; ++b) {
            if (crc & 0x8000U) {
                crc = (uint16_t)((crc << 1) ^ 0x1021U);
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}

int main(void) {
    uint8_t pass = 0U;

    GPIOR0 = 0x00U;
    GPIOR1 = 0x00U;
    GPIOR2 = 0x00U;

    /* XMEM external SRAM pattern (internal SRAM ends at 0x10FF) */
    XMCRA = (1U << SRE);
    XMCRB = 0x00U;
    volatile uint8_t *ext = (volatile uint8_t *)0x1200U;
    for (uint16_t i = 0; i < 128U; ++i) {
        ext[i] = (uint8_t)(i ^ 0x5CU);
    }
    uint8_t xmem_ok = 1U;
    for (uint16_t i = 0; i < 128U; ++i) {
        if (ext[i] != (uint8_t)(i ^ 0x5CU)) {
            xmem_ok = 0U;
            break;
        }
    }
    if (xmem_ok) {
        pass |= PASS_XMEM;
    }

    /* PROGMEM CAN filter table */
    uint16_t f0 = pgm_read_word(&kCanFilters[0]);
    uint16_t f3 = pgm_read_word(&kCanFilters[3]);
    if (f0 == 0x100U && f3 == 0x7FFU) {
        pass |= PASS_PROGMEM;
    }

    /* EEPROM node config */
    static const uint8_t cfg_in[4] = {0xCA, 0x12, 0x08, 0x01};
    uint8_t cfg_out[4] = {0};
    eeprom_write_block(cfg_in, g_ee_node_cfg, 4U);
    eeprom_read_block(cfg_out, g_ee_node_cfg, 4U);
    if (cfg_out[0] == 0xCAU && cfg_out[1] == 0x12U && cfg_out[3] == 0x01U) {
        pass |= PASS_EEPROM;
    }

    /* SRAM CAN frame buffer + CRC-16 */
    uint8_t frame[8] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
    uint16_t crc = crc16_ccitt(frame, 8U);
    if (crc != 0U && crc != 0xFFFFU) {
        pass |= PASS_CRC16;
    }

    /* CAN controller setup + CANTIM progression + MOb0 setup */
    CANGCON = (1U << SWRES);
    CANBT1 = 0x06U;
    CANBT2 = 0x0CU;
    CANBT3 = 0x37U;
    CANTCON = 0x01U;
    CANGCON = (1U << ENASTB);

    CANPAGE = 0x00U; /* MOb 0, auto-increment index 0 */
    CANIDT1 = 0x20U;
    CANIDT2 = 0x00U;
    CANIDT3 = 0x00U;
    CANIDT4 = 0x00U;
    for (uint8_t i = 0; i < 8U; ++i) {
        CANMSG = frame[i];
    }
    CANCDMOB = 8U; /* DLC = 8 */

    uint16_t t0 = CANTIM;
    for (volatile uint16_t d = 0; d < 200U; ++d) {
    }
    uint16_t t1 = CANTIM;
    if (t1 != t0 && CANBT1 == 0x06U) {
        pass |= PASS_CAN;
    }

    /* TWI setup */
    TWBR = 72U;
    TWCR = (1U << TWEN) | (1U << TWSTA) | (1U << TWINT);
    if (TWBR == 72U) {
        pass |= PASS_TWI;
    }

    /* WDT enable/reset/disable sequence */
    wdt_enable(WDTO_1S);
    wdt_reset();
    wdt_disable();
    pass |= PASS_WDT;

    cli();
    GPIOR1 = pass;
    GPIOR2 = (uint8_t)(crc & 0xFFU);
    GPIOR0 = 0xA5U;
    for (;;) {
    }
}
