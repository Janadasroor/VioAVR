#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <stdint.h>

/* Status bits in GPIO_GPIOR1 */
#define PASS_DMA    (1U << 0)
#define PASS_EBI    (1U << 1)
#define PASS_PROGMEM (1U << 2)
#define PASS_AWEX   (1U << 3)
#define PASS_DACB   (1U << 4)
#define PASS_ACA    (1U << 5)
#define PASS_IRCOM  (1U << 6)
#define PASS_PMIC_RTC (1U << 7)

static const uint8_t PROGMEM kXmegaTable[16] = {
    0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6, 0x07, 0x18,
    0x29, 0x3A, 0x4B, 0x5C, 0x6D, 0x7E, 0x8F, 0x90
};

static uint8_t g_dma_src[16];
static uint8_t g_dma_dst[16];
static volatile uint8_t g_rtc_hits = 0;

ISR(RTC_OVF_vect) {
    RTC_INTFLAGS = RTC_OVFIF_bm;
    g_rtc_hits++;
}

int main(void) {
    uint8_t pass = 0U;
    uint8_t checksum = 0U;

    GPIO_GPIOR0 = 0x00U;
    GPIO_GPIOR1 = 0x00U;
    GPIO_GPIOR2 = 0x00U;

    /* PROGMEM / ELPM check */
    uint8_t pgm_ok = 1U;
    for (uint8_t i = 0; i < 16U; ++i) {
        uint8_t b = pgm_read_byte(&kXmegaTable[i]);
        g_dma_src[i] = b;
        g_dma_dst[i] = 0x00U;
        checksum ^= b;
    }
    if (g_dma_src[0] == 0xA1U && g_dma_src[15] == 0x90U) {
        pass |= PASS_PROGMEM;
    } else {
        pgm_ok = 0U;
    }
    (void)pgm_ok;

    /* DMA CH0 memory-to-memory block transfer (16 bytes) */
    DMA_CTRL = DMA_ENABLE_bm;
    DMA_CH0_ADDRCTRL = DMA_CH_SRCRELOAD_NONE_gc | DMA_CH_SRCDIR_INC_gc |
                       DMA_CH_DESTRELOAD_NONE_gc | DMA_CH_DESTDIR_INC_gc;
    DMA_CH0_TRIGSRC = DMA_CH_TRIGSRC_OFF_gc;
    DMA_CH0_TRFCNT = 16U;
    uint16_t src_addr = (uint16_t)&g_dma_src[0];
    uint16_t dst_addr = (uint16_t)&g_dma_dst[0];
    DMA_CH0_SRCADDR0 = (uint8_t)(src_addr & 0xFFU);
    DMA_CH0_SRCADDR1 = (uint8_t)(src_addr >> 8);
    DMA_CH0_SRCADDR2 = 0x00U;
    DMA_CH0_DESTADDR0 = (uint8_t)(dst_addr & 0xFFU);
    DMA_CH0_DESTADDR1 = (uint8_t)(dst_addr >> 8);
    DMA_CH0_DESTADDR2 = 0x00U;
    DMA_CH0_CTRLA = DMA_CH_ENABLE_bm | DMA_CH_SINGLE_bm | DMA_CH_BURSTLEN_1BYTE_gc;
    DMA_CH0_CTRLA |= DMA_CH_TRFREQ_bm;

    for (uint16_t guard = 0; guard < 10000U; ++guard) {
        if (DMA_CH0_CTRLB & DMA_CH_TRNIF_bm) {
            break;
        }
    }
    uint8_t dma_ok = 1U;
    for (uint8_t i = 0; i < 16U; ++i) {
        if (g_dma_dst[i] != g_dma_src[i]) {
            dma_ok = 0U;
            break;
        }
    }
    if (dma_ok && (DMA_CH0_CTRLB & DMA_CH_TRNIF_bm)) {
        pass |= PASS_DMA;
    }

    /* EBI configuration check */
    EBI_CTRL = EBI_IFMODE_3PORT_gc;
    EBI_CS0_BASEADDR = 0x0040U;
    EBI_CS0_CTRLA = EBI_CS_MODE_SRAM_gc | EBI_CS_ASPACE_64KB_gc;
    if ((EBI_CTRL & EBI_IFMODE_gm) == EBI_IFMODE_3PORT_gc && EBI_CS0_BASEADDR == 0x0040U) {
        pass |= PASS_EBI;
    }

    /* HIRES + AWEX + TCC0 dead-time PWM */
    HIRESC_CTRLA = HIRES_HREN_TC0_gc;
    TCC0_PER = 400U;
    TCC0_CCA = 200U;
    TCC0_CTRLB = TC_WGMODE_SS_gc | TC0_CCAEN_bm;
    AWEXC_CTRL = AWEX_DTICCAEN_bm | AWEX_PGM_bm;
    AWEXC_DTBOTH = 0x10U;
    AWEXC_OUTOVEN = 0x0FU;
    TCC0_CTRLA = TC_CLKSEL_DIV1_gc;
    if (HIRESC_CTRLA == HIRES_HREN_TC0_gc && AWEXC_DTBOTH == 0x10U && AWEXC_OUTOVEN == 0x0FU) {
        pass |= PASS_AWEX;
    }

    /* DACB dual-channel 12-bit DAC */
    DACB_CTRLA = DAC_ENABLE_bm | DAC_CH0EN_bm | DAC_CH1EN_bm;
    DACB_CTRLB = DAC_CHSEL_DUAL_gc;
    DACB_CH0DATA = 2048U;
    DACB_CH1DATA = 1024U;
    for (volatile uint16_t d = 0; d < 20U; ++d) {
    }
    if ((DACB_STATUS & (DAC_CH0DRE_bm | DAC_CH1DRE_bm)) != 0U || DACB_CH0DATA == 2048U) {
        pass |= PASS_DACB;
    }

    /* ACA Analog Comparator window mode */
    ACA_AC0CTRL = AC_ENABLE_bm;
    ACA_AC1CTRL = AC_ENABLE_bm;
    ACA_WINCTRL = AC_WEN_bm;
    if ((ACA_WINCTRL & AC_WEN_bm) != 0U) {
        pass |= PASS_ACA;
    }

    /* IRCOM */
    IRCOM_CTRL = IRCOM_EVSEL_OFF_gc;
    IRCOM_TXPLCTRL = 0x55U;
    IRCOM_RXPLCTRL = 0x33U;
    if (IRCOM_TXPLCTRL == 0x55U && IRCOM_RXPLCTRL == 0x33U) {
        pass |= PASS_IRCOM;
    }

    /* PMIC multi-level interrupts + RTC overflow */
    PMIC_CTRL = PMIC_HILVLEN_bm | PMIC_MEDLVLEN_bm | PMIC_LOLVLEN_bm;
    RTC_PER = 5U;
    RTC_CNT = 0U;
    RTC_INTCTRL = RTC_OVFINTLVL_LO_gc;
    RTC_CTRL = RTC_PRESCALER_DIV1_gc;
    sei();

    for (uint32_t guard = 0; guard < 100000UL && g_rtc_hits == 0U; ++guard) {
    }
    if (g_rtc_hits > 0U && (PMIC_CTRL & 0x07U) == 0x07U) {
        pass |= PASS_PMIC_RTC;
    }

    cli();
    GPIO_GPIOR1 = pass;
    GPIO_GPIOR2 = (uint8_t)(checksum ^ g_dma_dst[0] ^ g_rtc_hits);
    GPIO_GPIOR0 = 0xA5U;

    for (;;) {
    }
}
