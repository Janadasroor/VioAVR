#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <avr/eeprom.h>
#include <stdlib.h>
#include <stdint.h>

/* Status bits in GPIOR1 */
#define PASS_PROGMEM (1U << 0)
#define PASS_RING    (1U << 1)
#define PASS_HEAP    (1U << 2)
#define PASS_EEPROM  (1U << 3)
#define PASS_PLL     (1U << 4)
#define PASS_USB     (1U << 5)
#define PASS_TIMER4  (1U << 6)

static const uint8_t PROGMEM kUsbDesc[18] = {
    18, 0x01, 0x00, 0x02, 0x02, 0x00, 0x00, 64,
    0x41, 0x23, 0x36, 0x80, 0x00, 0x01, 0x01, 0x02, 0x03, 0x01
};

static uint8_t EEMEM g_ee_usb[4];

#define RING_SIZE 16U
static uint8_t g_ring[RING_SIZE];
static uint8_t g_head = 0, g_tail = 0;

static void ring_push(uint8_t v) {
    g_ring[g_head] = v;
    g_head = (uint8_t)((g_head + 1U) & (RING_SIZE - 1U));
}

static uint8_t ring_pop(void) {
    uint8_t v = g_ring[g_tail];
    g_tail = (uint8_t)((g_tail + 1U) & (RING_SIZE - 1U));
    return v;
}

int main(void) {
    uint8_t pass = 0U;
    uint8_t csum = 0U;

    GPIOR0 = 0x00U;
    GPIOR1 = 0x00U;
    GPIOR2 = 0x00U;

    /* PROGMEM USB descriptor table */
    for (uint8_t i = 0; i < sizeof(kUsbDesc); ++i) {
        csum ^= pgm_read_byte(&kUsbDesc[i]);
    }
    if (pgm_read_byte(&kUsbDesc[0]) == 18U && pgm_read_byte(&kUsbDesc[7]) == 64U) {
        pass |= PASS_PROGMEM;
    }

    /* SRAM ring buffer */
    for (uint8_t i = 0; i < 12U; ++i) {
        ring_push((uint8_t)(i + 0x30U));
    }
    uint8_t ring_ok = 1U;
    for (uint8_t i = 0; i < 12U; ++i) {
        if (ring_pop() != (uint8_t)(i + 0x30U)) {
            ring_ok = 0U;
        }
    }
    if (ring_ok) {
        pass |= PASS_RING;
    }

    /* Heap malloc/free */
    uint8_t *h = (uint8_t *)malloc(24U);
    if (h) {
        for (uint8_t i = 0; i < 24U; ++i) {
            h[i] = (uint8_t)(0xF0U - i);
        }
        uint8_t ok = 1U;
        for (uint8_t i = 0; i < 24U; ++i) {
            if (h[i] != (uint8_t)(0xF0U - i)) {
                ok = 0U;
            }
        }
        free(h);
        if (ok) {
            pass |= PASS_HEAP;
        }
    }

    /* EEPROM persistence */
    static const uint8_t ee_in[4] = {0x32U, 0x34U, 0xAAU, 0x55U};
    uint8_t ee_out[4] = {0};
    eeprom_write_block(ee_in, g_ee_usb, 4U);
    eeprom_read_block(ee_out, g_ee_usb, 4U);
    if (ee_out[0] == 0x32U && ee_out[2] == 0xAAU && ee_out[3] == 0x55U) {
        pass |= PASS_EEPROM;
    }

    /* PLL enable & wait for PLOCK */
    PLLCSR = (1U << PINDIV) | (1U << PLLE);
    for (uint16_t guard = 0; guard < 10000U; ++guard) {
        if (PLLCSR & (1U << PLOCK)) {
            pass |= PASS_PLL;
            break;
        }
    }

    /* USB controller init + EP0 config + UEDATX write */
    UHWCON = (1U << UVREGE);
    USBCON = (1U << USBE) | (1U << OTGPADE);
    UDCON = 0x00U; /* Attach */
    UENUM = 0U;
    UECONX = (1U << EPEN);
    UECFG0X = 0x00U; /* Control EP */
    UECFG1X = (1U << EPSIZE1) | (1U << EPSIZE0) | (1U << ALLOC);
    UEDATX = 0x5AU;
    if ((USBCON & (1U << USBE)) != 0U && (UECONX & (1U << EPEN)) != 0U) {
        pass |= PASS_USB;
    }

    /* Timer4 10-bit high-speed PWM */
    TC4H = 0x01U;
    OCR4C = 0xFFU; /* TOP = 511 */
    TC4H = 0x00U;
    OCR4A = 128U;
    TCCR4A = (1U << COM4A1) | (1U << PWM4A);
    TCCR4B = (1U << CS40);
    TCCR4C = 0x00U;
    TCCR4D = 0x00U; /* Fast PWM */
    for (volatile uint16_t d = 0; d < 200U; ++d) {
    }
    if (OCR4A == 128U && OCR4C == 0xFFU) {
        pass |= PASS_TIMER4;
    }

    cli();
    GPIOR1 = pass;
    GPIOR2 = csum;
    GPIOR0 = 0xA5U;
    for (;;) {
    }
}
