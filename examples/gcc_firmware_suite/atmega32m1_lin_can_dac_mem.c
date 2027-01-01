#include <avr/io.h>
#include <avr/eeprom.h>
#include <avr/pgmspace.h>
#include <stdint.h>

/* Status bits in GPIOR1 */
#define PASS_PROGMEM (1U << 0)
#define PASS_SRAM    (1U << 1)
#define PASS_EEPROM  (1U << 2)
#define PASS_LIN     (1U << 3)
#define PASS_CAN     (1U << 4)
#define PASS_DAC     (1U << 5)

static const uint8_t PROGMEM kLut[12] = {
    0x13, 0x26, 0x39, 0x4C, 0x5F, 0x62,
    0x75, 0x88, 0x9B, 0xAE, 0xC1, 0xD4
};

static uint8_t g_buf[12];

int main(void) {
    uint8_t pass = 0U;
    uint8_t checksum = 0U;

    GPIOR0 = 0x00U;
    GPIOR1 = 0x00U;
    GPIOR2 = 0x00U;

    /* 1. PROGMEM (LPM) + SRAM buffer */
    for (uint8_t i = 0; i < 12U; ++i) {
        uint8_t b = pgm_read_byte(&kLut[i]);
        g_buf[i] = b;
        checksum ^= b;
    }
    if (g_buf[0] == 0x13U && g_buf[11] == 0xD4U) {
        pass |= PASS_PROGMEM;
    }
    if (checksum != 0U) {
        pass |= PASS_SRAM;
    }

    /* 2. EEPROM write + readback */
    eeprom_write_byte((uint8_t *)0x0010U, checksum);
    eeprom_busy_wait();
    uint8_t ee_rb = eeprom_read_byte((const uint8_t *)0x0010U);
    if (ee_rb == checksum) {
        pass |= PASS_EEPROM;
    }

    /* 3. LIN/UART TX frame (2-byte frame: LCONF=00, LENA=1, LCMD=001) */
    LINCR = (1U << LSWRES);
    LINBTR = (1U << LDISR) | 8U;
    LINBRRL = 0U;
    LINBRRH = 0U;
    LINIDR = 0x21U;
    LINCR = (1U << LENA) | (1U << LCMD0);
    LINDAT = 0x4DU; /* 'M' */
    LINDAT = 0x31U; /* '1' */
    for (uint16_t guard = 0; guard < 5000U; ++guard) {
        if ((LINSIR & (1U << LTXOK)) != 0U) {
            break;
        }
    }
    if ((LINSIR & (1U << LTXOK)) != 0U && LINIDR == 0x21U) {
        pass |= PASS_LIN;
    }

    /* 4. CAN controller enable + timer prescaler + tick check */
    CANBT1 = 0x06U;
    CANTCON = 0x01U;
    CANGCON = (1U << ENASTB);
    uint16_t t0 = CANTIM;
    for (volatile uint16_t d = 0; d < 200U; ++d) {
    }
    uint16_t t1 = CANTIM;
    if ((CANGCON & (1U << ENASTB)) != 0U && CANBT1 == 0x06U && t1 != t0) {
        pass |= PASS_CAN;
    }

    /* 5. 10-bit DAC enable + output value 0x255 */
    DACON = (1U << DAEN) | (1U << DAOE);
    DACL = 0x55U;
    DACH = 0x02U;
    if ((DACON & ((1U << DAEN) | (1U << DAOE))) == ((1U << DAEN) | (1U << DAOE)) &&
        DACL == 0x55U && (DACH & 0x03U) == 0x02U) {
        pass |= PASS_DAC;
    }

    GPIOR1 = pass;
    GPIOR2 = (uint8_t)(checksum ^ ee_rb ^ 0x31U);
    GPIOR0 = 0xA5U;

    for (;;) {
    }
}
