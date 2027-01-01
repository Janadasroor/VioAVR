#include "doctest.h"

#include "vioavr/core/analog_signal_bank.hpp"
#include "vioavr/core/clkctrl.hpp"
#include "vioavr/core/crc8x.hpp"
#include "vioavr/core/dac.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/watchdog_timer.hpp"
#include "vioavr/core/wex.hpp"

using namespace vioavr::core;

TEST_CASE("Wave L: Crc8x unmapped descriptor and CTRLB mode switch resets seed") {
    Crc8xDescriptor empty_desc{};
    std::array<u16, 4> flash{};
    Crc8x unmapped{empty_desc, flash};
    CHECK(unmapped.mapped_ranges().empty());

    Crc8xDescriptor desc{};
    desc.ctrla_address = 0x0120U;
    desc.ctrlb_address = 0x0121U;
    desc.status_address = 0x0122U;
    desc.data_address = 0x0123U;
    desc.checksum_address = 0x0124U;
    Crc8x crc{desc, flash};
    crc.reset();
    // Feed a byte in CRC-16 mode to mutate checksum away from 0xFFFF
    crc.write(desc.data_address, 0xAAU);
    const u32 after_feed = static_cast<u32>(crc.read(desc.checksum_address)) |
                           (static_cast<u32>(crc.read(desc.checksum_address + 1U)) << 8U);
    CHECK(after_feed != 0xFFFFU);
    // Switch MODE bits [5:4] to 0x20 (CRC-32) -> checksum resets to 0xFFFFFFFF
    crc.write(desc.ctrlb_address, 0x20U);
    const u32 reset_32 = static_cast<u32>(crc.read(desc.checksum_address)) |
                         (static_cast<u32>(crc.read(desc.checksum_address + 1U)) << 8U) |
                         (static_cast<u32>(crc.read(desc.checksum_address + 2U)) << 16U) |
                         (static_cast<u32>(crc.read(desc.checksum_address + 3U)) << 24U);
    CHECK(reset_32 == 0xFFFFFFFFU);
}

TEST_CASE("Wave L: WatchdogTimer 4-cycle WDCE window expires via scheduler") {
    auto machine = Machine::create_for_device("ATmega328P");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    constexpr u16 kWdtcsr = 0x60U;

    // Start timed sequence: WDCE (0x10) | WDE (0x08)
    bus.write_data(kWdtcsr, 0x18U);
    CHECK((bus.read_data(kWdtcsr) & 0x10U) != 0U);

    // Advance past the 4-cycle window via scheduler
    bus.scheduler().advance_to(bus.scheduler().current_cycle() + 4U);
    CHECK((bus.read_data(kWdtcsr) & 0x10U) == 0U);
}

TEST_CASE("Wave L: Wex uses dtls_/dths_ directly and handles u16 wraparound in add_range") {
    WexDescriptor desc{};
    desc.ctrl_address = 0x0A80U;
    desc.dtboth_address = 0x0A81U;
    desc.dtls_address = 0x0A82U;
    desc.dths_address = 0x0A83U;
    Wex wex{"WEX0", desc};
    wex.reset();
    wex.write(desc.ctrl_address, 0x01U);
    wex.write(desc.dtboth_address, 5U);
    // Explicitly clear DTHS to 0 — must NOT fall back to DTBOTH
    wex.write(desc.dths_address, 0U);
    wex.set_wo_level(0U, true);
    CHECK(wex.get_output_level(0U, true) == true);
    // Falling edge uses DTLS (=5)
    wex.set_wo_level(0U, false);
    CHECK(wex.get_output_level(0U, true) == false);
    wex.tick(5U);
    CHECK(wex.get_output_level(0U, true) == true);

    // Wraparound address test (0xFFFF should not merge with 0x0000)
    WexDescriptor wrap_desc{};
    wrap_desc.ctrl_address = 0xFFFFU;
    wrap_desc.dtboth_address = 0x0001U;
    Wex wrap_wex{"WEX_WRAP", wrap_desc};
    CHECK(wrap_wex.mapped_ranges().size() == 2U);
}

TEST_CASE("Wave L: ClkCtrl Dx/Ex sets xosc32k and extclk ready bits") {
    ClkctrlDescriptor desc{};
    desc.ctrla_address = 0x0060U;
    desc.ctrlb_address = 0x0061U;
    desc.mclkstatus_address = 0x0063U;
    desc.oschfctrla_address = 0x0068U; // enables dx_ex_mode
    ClkCtrl clk{desc};
    clk.reset();
    clk.write(desc.ctrla_address, static_cast<u8>(ClkCtrl::ClockSource::xosc32k));
    const u8 xosc32k_status = clk.read(desc.mclkstatus_address);
    CHECK((xosc32k_status & ClkCtrl::XOSC32KS_MASK) != 0U);
    CHECK((xosc32k_status & ClkCtrl::PLLS_MASK) == 0U);
    clk.write(desc.ctrla_address, static_cast<u8>(ClkCtrl::ClockSource::extclk));
    const u8 extclk_status = clk.read(desc.mclkstatus_address);
    CHECK((extclk_status & ClkCtrl::EXTS_MASK) != 0U);
    CHECK((extclk_status & ClkCtrl::XOSCHFS_MASK) == 0U);
}

TEST_CASE("Wave L: EventSystem sync user callbacks register and unregister") {
    EvsysDescriptor desc{};
    desc.sync_channels_address = 0x0190U;
    desc.sync_channel_count = 2U;
    desc.sync_users_address = 0x01A0U;
    desc.sync_user_count = 2U;
    EventSystem evsys{desc};
    evsys.reset();

    int hits = 0;
    evsys.register_sync_user_callback(0U, [&](bool level) { if (level) ++hits; });
    evsys.write(desc.sync_channels_address, 0x05U);
    evsys.write(desc.sync_users_address, 0x01U);
    evsys.trigger_event(0x05U, true);
    CHECK(hits == 1);

    evsys.unregister_sync_user_callback(0U);
    evsys.trigger_event(0x05U, true);
    CHECK(hits == 1);
}

TEST_CASE("Wave L: Classic Dac outputs to dedicated channel 64 (not ADC ch0)") {
    DacDescriptor desc{};
    desc.dacon_address = 0x0076U;
    desc.dacl_address = 0x0078U;
    desc.dach_address = 0x0079U;
    desc.daen_mask = 0x01U;
    Dac dac{"DAC0", desc};
    AnalogSignalBank bank;
    bank.set_voltage(0U, 1.23);
    dac.set_analog_signal_bank(&bank);
    dac.reset();
    dac.set_vref(5.0);
    dac.write(desc.dacon_address, desc.daen_mask);
    dac.write(desc.dacl_address, 0x00U);
    dac.write(desc.dach_address, 0x02U); // 512 / 1024 * 5.0 = 2.5V
    CHECK(bank.voltage(0U) == doctest::Approx(1.23));
    CHECK(bank.voltage(64U) == doctest::Approx(2.5));
}

TEST_CASE("Wave L: GpioPort set_input_levels triggers PINnCTRL ISC edge interrupts") {
    PortDescriptor desc{};
    desc.name = "PORTA";
    desc.ddr_address = 0x0400U;
    desc.port_address = 0x0404U;
    desc.pin_address = 0x0408U;
    desc.intflags_address = 0x0409U;
    desc.pin_ctrl_base = 0x0410U;
    PinMux mux{1U};
    GpioPort port{desc, mux};
    port.reset();
    // Rising edge on PA0 (ISC = 0x02)
    port.write(desc.pin_ctrl_base, 0x02U);
    port.set_input_levels(0x00U);
    CHECK((port.read(desc.intflags_address) & 0x01U) == 0U);
    port.set_input_levels(0x01U);
    CHECK((port.read(desc.intflags_address) & 0x01U) != 0U);
}

TEST_CASE("Wave L: AVR-Dx/Ex BOOTSIZE == 0 means no boot section") {
    auto device = DeviceCatalog::find("AVR128DA48");
    REQUIRE(device != nullptr);
    REQUIRE(!device->nvm_ctrls.empty());
    Machine machine{*device};
    machine.reset();
    auto& bus = machine.bus();
    // BOOTSIZE = 0 (no boot section), CODESIZE = 2 (0x0000..0x03FF = APPCODE)
    bus.set_fuse(8U, 0U);
    bus.set_fuse(7U, 2U);
    // Enable BOOTRP (bit 1) only; APPCODEWP (bit 0) = 0
    bus.write_data(0x0034U, 0x9DU);
    bus.write_data(device->nvm_ctrls[0].ctrlb_address, 0x02U);
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0000U));
}
