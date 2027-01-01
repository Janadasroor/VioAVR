#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <avr/eeprom.h>
#include <avr/wdt.h>
#include <avr/sleep.h>
#include <stdlib.h>
#include <stdint.h>

/* Status bits in GPIOR1 */
#define PASS_XMEM   (1U << 0)
#define PASS_ELPM   (1U << 1)
#define PASS_EEPROM (1U << 2)
#define PASS_HEAP   (1U << 3)
#define PASS_STACK  (1U << 4)
#define PASS_TIMER5 (1U << 5)
#define PASS_USART3 (1U << 6)
#define PASS_WDT    (1U << 7)

static const uint8_t PROGMEM kLut[16] = {
    0x13, 0x27, 0x3B, 0x4F, 0x61, 0x73, 0x89, 0x9D,
    0xAF, 0xB5, 0xC7, 0xD9, 0xE3, 0xF1, 0x5A, 0xA5
};

static uint8_t EEMEM g_ee_buf[8];

static volatile uint8_t g_timer5_hits = 0;
static volatile uint8_t g_wdt_hits = 0;

ISR(TIMER5_COMPA_vect) {
    g_timer5_hits++;
}

ISR(WDT_vect) {
    g_wdt_hits++;
}

static uint16_t stack_checksum(uint8_t depth) {
    volatile uint8_t local = (uint8_t)(depth * 17U + 3U);
    if (depth == 0) {
        return local;
    }
    return (uint16_t)(local + stack_checksum((uint8_t)(depth - 1U)));
}

static uint8_t test_xmem(void) {
    XMCRA = (1U << SRE);
    XMCRB = 0x00U;
    volatile uint8_t *ext = (volatile uint8_t *)0x2200U;
    for (uint16_t i = 0; i < 0x0400U; ++i) {
        ext[i] = (uint8_t)((i * 37U + 0x5AU) & 0xFFU);
    }
    for (uint16_t i = 0; i < 0x0400U; ++i) {
        uint8_t expected = (uint8_t)((i * 37U + 0x5AU) & 0xFFU);
        if (ext[i] != expected) {
            return 0U;
        }
    }
    return 1U;
}

static uint8_t test_elpm(uint8_t *sum_out) {
    uint32_t base = (uint32_t)(uint16_t)&kLut[0];
    uint8_t sum = 0;
    for (uint8_t i = 0; i < 16U; ++i) {
        uint8_t b = pgm_read_byte_far(base + i);
        if (b != pgm_read_byte(&kLut[i])) {
            return 0U;
        }
        sum ^= b;
    }
    *sum_out = sum;
    return 1U;
}

static uint8_t test_eeprom(void) {
    static const uint8_t src[8] = {0xDE, 0xAD, 0xBE, 0xEF, 0x12, 0x34, 0x56, 0x78};
    uint8_t dst[8] = {0};
    eeprom_write_block(src, g_ee_buf, sizeof(src));
    eeprom_read_block(dst, g_ee_buf, sizeof(dst));
    for (uint8_t i = 0; i < sizeof(src); ++i) {
        if (dst[i] != src[i]) {
            return 0U;
        }
    }
    return 1U;
}

static uint8_t test_heap(void) {
    uint8_t *buf = (uint8_t *)malloc(32U);
    if (!buf) {
        return 0U;
    }
    for (uint8_t i = 0; i < 32U; ++i) {
        buf[i] = (uint8_t)(i ^ 0xA5U);
    }
    uint8_t ok = 1U;
    for (uint8_t i = 0; i < 32U; ++i) {
        if (buf[i] != (uint8_t)(i ^ 0xA5U)) {
            ok = 0U;
            break;
        }
    }
    free(buf);
    return ok;
}

static void usart3_init_and_send(void) {
    UBRR3H = 0U;
    UBRR3L = 103U; /* 9600 baud @ 16 MHz */
    UCSR3C = (1U << UCSZ31) | (1U << UCSZ30);
    UCSR3B = (1U << TXEN3);
    static const char msg[] = "M2560";
    for (uint8_t i = 0; msg[i] != '\0'; ++i) {
        while (!(UCSR3A & (1U << UDRE3))) {
        }
        UDR3 = (uint8_t)msg[i];
    }
    /* Wait for final byte shift-out */
    for (volatile uint16_t d = 0; d < 200U; ++d) {
    }
}

int main(void) {
    uint8_t pass = 0U;
    uint8_t elpm_sum = 0U;

    GPIOR0 = 0x00U;
    GPIOR1 = 0x00U;
    GPIOR2 = 0x00U;

    if (test_xmem()) {
        pass |= PASS_XMEM;
    }
    if (test_elpm(&elpm_sum)) {
        pass |= PASS_ELPM;
    }
    if (test_eeprom()) {
        pass |= PASS_EEPROM;
    }
    if (test_heap()) {
        pass |= PASS_HEAP;
    }

    uint16_t sc = stack_checksum(6U);
    /* sum_{k=0..6} (17*k + 3) = 17*21 + 21 = 378 */
    if (sc == 378U) {
        pass |= PASS_STACK;
    }

    /* Timer5 16-bit CTC mode, prescaler 1, OCR5A = 100 */
    TCCR5A = 0x00U;
    TCCR5B = (1U << WGM52) | (1U << CS50);
    OCR5A = 100U;
    TIMSK5 = (1U << OCIE5A);

    /* WDT interrupt mode, shortest timeout (~16 ms) */
    cli();
    wdt_reset();
    WDTCSR = (1U << WDCE) | (1U << WDE);
    WDTCSR = (1U << WDIE);

    sei();

    usart3_init_and_send();
    pass |= PASS_USART3;

    /* Wait for Timer5 compare match ISR */
    for (uint32_t guard = 0; guard < 10000UL && g_timer5_hits < 2U; ++guard) {
    }
    if (g_timer5_hits >= 2U) {
        pass |= PASS_TIMER5;
    }

    /* Wait for WDT interrupt ISR (~256k cycles @ 16 MHz) */
    for (uint32_t guard = 0; guard < 200000UL && g_wdt_hits == 0U; ++guard) {
    }
    if (g_wdt_hits > 0U) {
        pass |= PASS_WDT;
    }

    cli();
    wdt_disable();

    GPIOR1 = pass;
    GPIOR2 = (uint8_t)(elpm_sum ^ (uint8_t)sc ^ g_timer5_hits);
    GPIOR0 = 0xA5U;

    set_sleep_mode(SLEEP_MODE_PWR_DOWN);
    for (;;) {
        sleep_cpu();
    }
}
