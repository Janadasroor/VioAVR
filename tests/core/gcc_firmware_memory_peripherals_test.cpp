#include "doctest.h"

#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/devices/at90can128.hpp"
#include "vioavr/core/devices/at90pwm316.hpp"
#include "vioavr/core/devices/atmega169p.hpp"
#include "vioavr/core/devices/atmega2560.hpp"
#include "vioavr/core/devices/atmega32m1.hpp"
#include "vioavr/core/devices/atmega32u4.hpp"
#include "vioavr/core/devices/xmega/atxmega128a1u.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/uart.hpp"
#include "vioavr/core/xmega_dac.hpp"

#include <cstdint>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;
using namespace vioavr::core;

namespace {

#ifndef VIOAVR_SOURCE_DIR
#define VIOAVR_SOURCE_DIR "."
#endif

fs::path firmware_hex_path(const char* filename) {
    return fs::path(VIOAVR_SOURCE_DIR) / "examples" / "gcc_firmware_suite" / filename;
}

struct RunResult {
    u8 gpior0 {};
    u8 gpior1 {};
    u8 gpior2 {};
    u64 cycles {};
    std::string uart_tx;
};

RunResult run_until_sentinel(Machine& m,
                             u16 gpior0_addr,
                             u16 gpior1_addr,
                             u16 gpior2_addr,
                             u64 max_cycles,
                             Uart* capture_uart = nullptr) {
    RunResult res;
    constexpr u64 kChunk = 256U;
    while (res.cycles < max_cycles) {
        m.run(kChunk);
        res.cycles += kChunk;
        if (capture_uart) {
            while (capture_uart->has_tx_byte()) {
                res.uart_tx.push_back(static_cast<char>(capture_uart->read_tx_byte() & 0xFFU));
            }
        }
        if (m.bus().read_data(gpior0_addr) == 0xA5U) {
            break;
        }
    }
    if (capture_uart) {
        while (capture_uart->has_tx_byte()) {
            res.uart_tx.push_back(static_cast<char>(capture_uart->read_tx_byte() & 0xFFU));
        }
    }
    res.gpior0 = m.bus().read_data(gpior0_addr);
    res.gpior1 = m.bus().read_data(gpior1_addr);
    res.gpior2 = m.bus().read_data(gpior2_addr);
    return res;
}

void load_firmware(Machine& m, const fs::path& path, bool jit_enabled) {
    REQUIRE(fs::exists(path));
    const auto image = HexImageLoader::load_file(path.string(), m.bus().device());
    m.bus().load_image(image);
    m.reset();
    m.cpu().enable_jit(jit_enabled);
}

} // namespace

TEST_CASE("GCC firmware: ATmega2560 XMEM/ELPM/EEPROM/heap/stack/Timer5/USART3/WDT") {
    const auto path = firmware_hex_path("atmega2560_xmem_elpm_eeprom.hex");

    auto run_mode = [&](bool jit_enabled) {
        Machine m(devices::atmega2560);
        load_firmware(m, path, jit_enabled);

        auto uarts = m.peripherals_of_type<Uart>();
        REQUIRE(uarts.size() >= 4U);
        Uart* usart3 = uarts[3];

        // GPIOR0=0x3E, GPIOR1=0x4A, GPIOR2=0x4B on ATmega2560
        auto r = run_until_sentinel(m, 0x3EU, 0x4AU, 0x4BU, 1'500'000ULL, usart3);
        CHECK(r.gpior0 == 0xA5U);
        CHECK(r.gpior1 == 0xFFU);
        CHECK(r.uart_tx == "M2560");
        // Verify XMEM remained enabled
        CHECK((m.bus().read_data(0x74U) & 0x80U) != 0U);
        // Verify Timer5 OCR5A configured
        CHECK(m.bus().read_data(0x128U) == 100U);
        return r;
    };

    const auto interp = run_mode(false);
    const auto jit = run_mode(true);
    CHECK(interp.gpior1 == jit.gpior1);
    CHECK(interp.gpior2 == jit.gpior2);
    CHECK(interp.uart_tx == jit.uart_tx);
}

TEST_CASE("GCC firmware: ATxmega128A1U DMA/EBI/PROGMEM/HIRES/AWEX/DACB/ACA/IRCOM/PMIC/RTC") {
    const auto path = firmware_hex_path("atxmega128a1u_dma_ebi_hires_awex_dac_ac.hex");

    Machine m(devices::atxmega128a1u);
    load_firmware(m, path, false);

    // GPIO_GPIOR0=0x00, GPIO_GPIOR1=0x01, GPIO_GPIOR2=0x02 on ATxmega128A1U
    auto r = run_until_sentinel(m, 0x00U, 0x01U, 0x02U, 1'500'000ULL);
    CHECK(r.gpior0 == 0xA5U);
    // All 8 bits pass: DMA, EBI, PROGMEM, AWEX/HIRES/TCC0, DACB, ACA, IRCOM, PMIC/RTC (MED).
    CHECK(r.gpior1 == 0xFFU);
    CHECK(r.gpior2 != 0x00U);
    CHECK((m.bus().read_data(256U) & 0x80U) != 0U);      // DMA_CTRL ENABLE
    CHECK((m.bus().read_data(0x0111U) & 0x10U) != 0U);   // DMA_CH0_CTRLB.TRNIF
    CHECK((m.bus().read_data(0x0103U) & 0x01U) != 0U);   // DMA_INTFLAGS.CH0TRNIF
    CHECK(m.bus().read_data(1026U) == 0x02U);            // RTC_INTCTRL = MED
    CHECK(m.bus().read_data(0x2000U) != 0x00U);          // g_rtc_hits (RTC ISR fired)

    // Live peripheral checks
    CHECK(m.bus().read_data(0x0890U) == 0x01U); // HIRESC_CTRLA
    CHECK(m.bus().read_data(2182U) == 0x10U);   // AWEXC_DTBOTH
    CHECK(m.bus().read_data(2188U) == 0x0FU);   // AWEXC_OUTOVEN
    CHECK((m.bus().read_data(902U) & 0x10U) != 0U); // ACA_WINCTRL WEN
    CHECK(m.bus().read_data(2297U) == 0x55U);   // IRCOM_TXPLCTRL
    CHECK(m.bus().read_data(2298U) == 0x33U);   // IRCOM_RXPLCTRL
    CHECK((m.bus().read_data(162U) & 0x07U) == 0x07U); // PMIC_CTRL
    CHECK((m.bus().read_data(1088U) & 0x03U) != 0U);   // EBI_CTRL

    // DACB should have written data registers
    auto dacs = m.peripherals_of_type<XmegaDac>();
    REQUIRE(dacs.size() >= 2U);
    CHECK(m.bus().read_data(824U) == (2048U & 0xFFU));
    CHECK(m.bus().read_data(825U) == (2048U >> 8U));
}

TEST_CASE("GCC firmware: ATmega32U4 PROGMEM/ring/heap/EEPROM/PLL/USB/Timer4") {
    const auto path = firmware_hex_path("atmega32u4_usb_pll_timer4_mem.hex");

    auto run_mode = [&](bool jit_enabled) {
        Machine m(devices::atmega32u4);
        load_firmware(m, path, jit_enabled);

        auto r = run_until_sentinel(m, 0x3EU, 0x4AU, 0x4BU, 500'000ULL);
        CHECK(r.gpior0 == 0xA5U);
        CHECK(r.gpior1 == 0x7FU);
        CHECK((m.bus().read_data(0x49U) & 0x01U) != 0U); // PLLCSR.PLOCK
        CHECK((m.bus().read_data(0xD8U) & 0x80U) != 0U); // USBCON.USBE
        CHECK(m.bus().read_data(0xCFU) == 128U);         // OCR4A
        CHECK(m.bus().read_data(0xD1U) == 0xFFU);        // OCR4C
        return r;
    };

    const auto interp = run_mode(false);
    const auto jit = run_mode(true);
    CHECK(interp.gpior1 == jit.gpior1);
    CHECK(interp.gpior2 == jit.gpior2);
}

TEST_CASE("GCC firmware: AT90CAN128 XMEM/PROGMEM/EEPROM/CRC16/CAN/TWI/WDT") {
    const auto path = firmware_hex_path("at90can128_can_twi_wdt_mem.hex");

    auto run_mode = [&](bool jit_enabled) {
        Machine m(devices::at90can128);
        load_firmware(m, path, jit_enabled);

        auto r = run_until_sentinel(m, 0x3EU, 0x4AU, 0x4BU, 500'000ULL);
        CHECK(r.gpior0 == 0xA5U);
        CHECK(r.gpior1 == 0x7FU);
        CHECK(m.bus().read_data(0xE2U) == 0x06U); // CANBT1
        CHECK(m.bus().read_data(0xB8U) == 72U);   // TWBR
        return r;
    };

    const auto interp = run_mode(false);
    const auto jit = run_mode(true);
    CHECK(interp.gpior1 == jit.gpior1);
    CHECK(interp.gpior2 == jit.gpior2);
}

TEST_CASE("GCC firmware: ATmega169P PROGMEM/framebuffer/EEPROM/LCD/USI/PCINT") {
    const auto path = firmware_hex_path("atmega169p_lcd_usi_pcint_mem.hex");

    auto run_mode = [&](bool jit_enabled) {
        Machine m(devices::atmega169p);
        load_firmware(m, path, jit_enabled);

        auto r = run_until_sentinel(m, 0x3EU, 0x4AU, 0x4BU, 500'000ULL);
        CHECK(r.gpior0 == 0xA5U);
        CHECK(r.gpior1 == 0x3FU);
        CHECK((m.bus().read_data(0xE4U) & 0x80U) != 0U); // LCDCRA.LCDEN
        CHECK(m.bus().read_data(0xECU) == 0x3FU);        // LCDDR0 = font[0]
        CHECK(m.bus().read_data(0xECU + 10U) == static_cast<u8>(~0x3FU)); // LCDDR10
        CHECK(m.bus().read_data(0x6BU) == 0x33U);        // PCMSK0
        return r;
    };

    const auto interp = run_mode(false);
    const auto jit = run_mode(true);
    CHECK(interp.gpior1 == jit.gpior1);
    CHECK(interp.gpior2 == jit.gpior2);
}

TEST_CASE("GCC firmware: AT90PWM316 PROGMEM/filter/EEPROM/EUSART/PSC/DAC/AMP/AC") {
    const auto path = firmware_hex_path("at90pwm316_psc_dac_amp_ac_eusart_mem.hex");

    auto run_mode = [&](bool jit_enabled) {
        Machine m(devices::at90pwm316);
        load_firmware(m, path, jit_enabled);

        auto uarts = m.peripherals_of_type<Uart>();
        REQUIRE(uarts.size() >= 1U);
        Uart* uart0 = uarts[0];

        // GPIOR0=0x3E, GPIOR1=0x39, GPIOR2=0x3A on AT90PWM316
        auto r = run_until_sentinel(m, 0x3EU, 0x39U, 0x3AU, 500'000ULL, uart0);
        CHECK(r.gpior0 == 0xA5U);
        CHECK(r.gpior1 == 0xFFU);
        CHECK(r.uart_tx == "PWM316");
        CHECK((m.bus().read_data(0xDBU) & 0x01U) != 0U); // PCTL0.PRUN0
        CHECK((m.bus().read_data(0xAAU) & 0x03U) == 0x03U); // DACON DAEN|DAOE
        CHECK((m.bus().read_data(0x76U) & 0x80U) != 0U); // AMP0CSR.AMP0EN
        CHECK((m.bus().read_data(0xADU) & 0x80U) != 0U); // AC0CON.AC0EN
        return r;
    };

    const auto interp = run_mode(false);
    const auto jit = run_mode(true);
    CHECK(interp.gpior1 == jit.gpior1);
    CHECK(interp.gpior2 == jit.gpior2);
    CHECK(interp.uart_tx == jit.uart_tx);
}

TEST_CASE("GCC firmware: ATmega32M1 LIN/CAN/DAC/PROGMEM/EEPROM/SRAM") {
    const auto path = firmware_hex_path("atmega32m1_lin_can_dac_mem.hex");

    auto run_mode = [&](bool jit_enabled) {
        Machine m(devices::atmega32m1);
        load_firmware(m, path, jit_enabled);

        // GPIOR0=0x3E, GPIOR1=0x39, GPIOR2=0x3A on ATmega32M1
        auto r = run_until_sentinel(m, 0x3EU, 0x39U, 0x3AU, 500'000ULL);
        CHECK(r.gpior0 == 0xA5U);
        CHECK(r.gpior1 == 0x3FU);
        CHECK(r.gpior2 != 0x00U);
        CHECK((m.bus().read_data(0xC9U) & 0x02U) != 0U); // LINSIR.LTXOK
        CHECK(m.bus().read_data(0xD0U) == 0x21U);        // LINIDR
        CHECK((m.bus().read_data(0xD8U) & 0x02U) != 0U); // CANGCON.ENASTB
        CHECK(m.bus().read_data(0xE2U) == 0x06U);        // CANBT1
        CHECK((m.bus().read_data(0x90U) & 0x03U) == 0x03U); // DACON DAEN|DAOE
        CHECK(m.bus().read_data(0x91U) == 0x55U);        // DACL
        CHECK((m.bus().read_data(0x92U) & 0x03U) == 0x02U); // DACH
        return r;
    };

    const auto interp = run_mode(false);
    const auto jit = run_mode(true);
    CHECK(interp.gpior1 == jit.gpior1);
    CHECK(interp.gpior2 == jit.gpior2);
}
