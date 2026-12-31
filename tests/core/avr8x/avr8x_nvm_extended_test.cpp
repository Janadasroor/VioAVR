#include "doctest.h"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/memory_bus.hpp"

using namespace vioavr::core;

static constexpr u16 CTRLA = 0x1000;
static constexpr u16 CTRLB = 0x1001;
static constexpr u16 STATUS = 0x1002;
static constexpr u16 INTCTRL = 0x1003;
static constexpr u16 INTFLAGS = 0x1004;
static constexpr u16 DATA = 0x1006;
static constexpr u16 ADDR = 0x1008;
static constexpr u16 FLASH_MAP = 0x4000;

TEST_CASE("AVR8X NVMCTRL - Page Erase") {
    auto device = DeviceCatalog::find("ATmega4809");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();

    // Write 0xDEAD to flash word 0 via page buffer + page write
    bus.write_data(FLASH_MAP, 0xAD);
    bus.write_data(FLASH_MAP + 1, 0xDE);
    bus.write_data(ADDR, 0x00);
    bus.write_data(ADDR + 1, 0x00);
    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLA, 0x01);
    bus.tick_peripherals(70000);
    CHECK(bus.flash_words()[0] == 0xDEAD);

    // Erase via PAGEERASE
    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLA, 0x02);
    CHECK((bus.read_data(STATUS) & 0x01) != 0);
    bus.tick_peripherals(70000);
    CHECK((bus.read_data(STATUS) & 0x01) == 0);
    CHECK(bus.flash_words()[0] == 0xFFFF);
}

TEST_CASE("AVR8X NVMCTRL - Page Erase Write") {
    auto device = DeviceCatalog::find("ATmega4809");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();

    bus.write_data(FLASH_MAP, 0x42);
    bus.write_data(FLASH_MAP + 1, 0x24);
    bus.write_data(ADDR, 0x00);
    bus.write_data(ADDR + 1, 0x00);

    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLA, 0x03);
    CHECK((bus.read_data(STATUS) & 0x01) != 0);
    bus.tick_peripherals(70000);
    CHECK((bus.read_data(STATUS) & 0x01) == 0);
    CHECK(bus.flash_words()[0] == 0x2442);
}

TEST_CASE("AVR8X NVMCTRL - Chip Erase") {
    auto device = DeviceCatalog::find("ATmega4809");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();

    // Write 0xDEAD to flash word 0
    bus.write_data(FLASH_MAP, 0xAD);
    bus.write_data(FLASH_MAP + 1, 0xDE);
    bus.write_data(ADDR, 0x00);
    bus.write_data(ADDR + 1, 0x00);
    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLA, 0x01);
    bus.tick_peripherals(70000);
    CHECK(bus.flash_words()[0] == 0xDEAD);

    // Chip erase
    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLA, 0x05);
    CHECK((bus.read_data(STATUS) & 0x01) != 0);
    bus.tick_peripherals(1700000);
    CHECK((bus.read_data(STATUS) & 0x01) == 0);
    CHECK(bus.flash_words()[0] == 0xFFFF);
    CHECK(bus.flash_words()[127] == 0xFFFF);
}

TEST_CASE("AVR8X NVMCTRL - Interrupt on Completion") {
    auto device = DeviceCatalog::find("ATmega4809");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();

    // Enable NVM ready interrupt
    bus.write_data(INTCTRL, 0x01);

    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLA, 0x02);
    CHECK((bus.read_data(INTFLAGS) & 0x01) == 0);

    bus.tick_peripherals(70000);

    CHECK((bus.read_data(INTFLAGS) & 0x01) != 0);

    // Clear by writing 1
    bus.write_data(INTFLAGS, 0x01);
    CHECK((bus.read_data(INTFLAGS) & 0x01) == 0);
}

TEST_CASE("AVR8X NVMCTRL - Data Register") {
    auto device = DeviceCatalog::find("ATmega4809");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();

    bus.write_data(DATA, 0x34);
    CHECK(bus.read_data(DATA) == 0x34);
    CHECK(bus.read_data(DATA + 1) == 0x00);

    bus.write_data(DATA + 1, 0x12);
    CHECK(bus.read_data(DATA) == 0x34);
    CHECK(bus.read_data(DATA + 1) == 0x12);
}

TEST_CASE("AVR8X NVMCTRL - CTRLB Wait States") {
    auto device = DeviceCatalog::find("ATmega4809");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();

    CHECK(bus.flash_wait_states() == 0);

    // ATmega4809 NVMCTRL.CTRLB bits [1:0] are APCWP/BOOTLOCK (not wait states) and require CCP=SPM
    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLB, 0x03);
    CHECK(bus.flash_wait_states() == 0);

    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLB, 0x01);
    CHECK(bus.flash_wait_states() == 0);
}

TEST_CASE("AVR8X NVMCTRL - EESAVE Fuse Preserves EEPROM on Chip Erase") {
    auto device = DeviceCatalog::find("ATmega4809");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();
    constexpr u16 EEPROM_MAP = 0x1400U;

    // Seed EEPROM byte 0 = 0x5A via mapped write + EEERWP (0x08)
    bus.write_data(EEPROM_MAP, 0x5AU);
    bus.write_data(ADDR, 0x00U);
    bus.write_data(ADDR + 1, 0x14U);
    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLA, 0x08U);
    bus.tick_peripherals(70000);
    CHECK(bus.read_data(EEPROM_MAP) == 0x5AU);

    // EESAVE = 1 (SYSCFG0 bit 0) -> EEPROM must be preserved on CHER
    bus.set_fuse(5U, bus.fuse(5U) | 0x01U);
    CHECK(bus.eesave_enabled());
    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLA, 0x05U);
    bus.tick_peripherals(1700000);
    CHECK(bus.read_data(EEPROM_MAP) == 0x5AU);

    // EESAVE = 0 (SYSCFG0 bit 0 cleared) -> EEPROM must be erased on CHER
    bus.set_fuse(5U, bus.fuse(5U) & ~0x01U);
    CHECK_FALSE(bus.eesave_enabled());
    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLA, 0x05U);
    bus.tick_peripherals(1700000);
    CHECK(bus.read_data(EEPROM_MAP) == 0xFFU);
}

TEST_CASE("AVR8X NVMCTRL - ATmega4809 BOOTEND/APPEND Write Protection") {
    auto device = DeviceCatalog::find("ATmega4809");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();

    // BOOTEND = 2 (0x0000..0x01FF = BOOT, 512B), APPEND = 4 (0x0200..0x03FF = APPCODE, 512B)
    bus.set_fuse(8U, 2U); // BOOTEND
    bus.set_fuse(7U, 4U); // APPEND

    // Unlocked: can inspect boundaries
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0000U));
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0200U));
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0400U));

    // BOOTLOCK (CTRLB bit 1) blocks writes to BOOT section only (CCP=IOREG protected)
    bus.write_data(0x0034U, 0xD8U); bus.write_data(CTRLB, 0x02U);
    CHECK(bus.is_flash_byte_write_protected(0x0000U));
    CHECK(bus.is_flash_byte_write_protected(0x01FEU));
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0200U));

    // Attempted PAGEWRITE to BOOT section (0x0000) must be blocked
    bus.write_data(FLASH_MAP, 0x34U);
    bus.write_data(FLASH_MAP + 1, 0x12U);
    bus.write_data(ADDR, 0x00U);
    bus.write_data(ADDR + 1, 0x00U);
    bus.write_data(0x0034U, 0x9DU); bus.write_data(CTRLA, 0x01U);
    bus.tick_peripherals(70000);
    CHECK(bus.flash_words()[0] == 0xFFFFU);

    // APCWP (CTRLB bit 0) blocks APPCODE, leaves APPDATA writable (CCP=IOREG protected)
    bus.write_data(0x0034U, 0xD8U); bus.write_data(CTRLB, 0x01U);
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0000U));
    CHECK(bus.is_flash_byte_write_protected(0x0200U));
    CHECK(bus.is_flash_byte_write_protected(0x03FEU));
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0400U));
}

TEST_CASE("AVR8X NVMCTRL - AVR128DA48 BOOTSIZE/CODESIZE Write Protection & No BOOTROW") {
    auto device = DeviceCatalog::find("AVR128DA48");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();

    // ATDF verified: AVR128DA48 has no BOOTROW
    CHECK(bus.boot_row_size() == 0U);

    // BOOTSIZE = 1 (0x0000..0x01FF = BOOT, 512B), CODESIZE = 2 (0x0200..0x05FF = APPCODE, 1024B)
    bus.set_fuse(8U, 1U); // BOOTSIZE
    bus.set_fuse(7U, 2U); // CODESIZE

    bus.write_data(0x0034U, 0xD8U); bus.write_data(0x1001U, 0x02U); // BOOTRP
    CHECK(bus.is_flash_byte_write_protected(0x0000U));
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0200U));

    bus.write_data(0x0034U, 0xD8U); bus.write_data(0x1001U, 0x01U); // APPCODEWP
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0000U));
    CHECK(bus.is_flash_byte_write_protected(0x0200U));
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0600U));

    bus.write_data(0x0034U, 0xD8U); bus.write_data(0x1001U, 0x04U); // APPDATAWP
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0200U));
    CHECK(bus.is_flash_byte_write_protected(0x0600U));
}

TEST_CASE("AVR8X NVMCTRL - AVR64DU32 BOOTROW at 0x1100 (256B)") {
    auto device = DeviceCatalog::find("AVR64DU32");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();

    CHECK(bus.boot_row_size() == 0x100U);
    CHECK(bus.read_data(0x1100U) == 0xFFU);
    bus.write_data(0x1100U, 0xA5U);
    bus.write_data(0x11FFU, 0x5AU);
    CHECK(bus.read_data(0x1100U) == 0xA5U);
    CHECK(bus.read_data(0x11FFU) == 0x5AU);
}
