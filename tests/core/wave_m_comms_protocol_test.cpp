#include "doctest.h"

#include "vioavr/core/can.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/devices/at90can128.hpp"
#include "vioavr/core/devices/atmega32u4.hpp"
#include "vioavr/core/eusart.hpp"
#include "vioavr/core/hc05.hpp"
#include "vioavr/core/ircom.hpp"
#include "vioavr/core/lin.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/spi.hpp"
#include "vioavr/core/spi8x.hpp"
#include "vioavr/core/twi.hpp"
#include "vioavr/core/twi8x.hpp"
#include "vioavr/core/usb.hpp"
#include "vioavr/core/usi.hpp"
#include "vioavr/core/vcd_writer.hpp"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

using namespace vioavr::core;

namespace {

LinDescriptor make_lin_desc(u16 ctrla_addr = 0x00C8U) {
    LinDescriptor d{};
    d.ctrla_address = ctrla_addr;
    d.vector_index = 18U;
    d.lincr_lswres_mask = 0x80U;
    d.lincr_lin13_mask = 0x40U;
    d.lincr_lconf_mask = 0x30U;
    d.lincr_lena_mask = 0x08U;
    d.lincr_lcmd_mask = 0x07U;
    d.linsir_lidst_mask = 0xE0U;
    d.linsir_lbusy_mask = 0x10U;
    d.linsir_lerr_mask = 0x08U;
    d.linsir_lidok_mask = 0x04U;
    d.linsir_ltxok_mask = 0x02U;
    d.linsir_lrxok_mask = 0x01U;
    return d;
}

UsiDescriptor make_usi_desc() {
    UsiDescriptor d{};
    d.usicr_address = 0x2DU;
    d.usisr_address = 0x2EU;
    d.usidr_address = 0x2FU;
    d.usibr_address = 0x30U;
    d.start_vector_index = 13U;
    d.overflow_vector_index = 14U;
    d.sda_pin_address = 0x38U;
    d.sda_pin_bit = 0U;
    d.scl_pin_address = 0x38U;
    d.scl_pin_bit = 2U;
    d.do_pin_address = 0x38U;
    d.do_pin_bit = 1U;
    return d;
}

} // namespace

TEST_CASE("Wave M [TWI8X]: master releases SDA during read_data bits and slave accepts Sr") {
    const auto* dev = DeviceCatalog::find("ATmega4809");
    REQUIRE(dev != nullptr);
    Machine machine(*dev);
    auto& bus = machine.bus();
    machine.reset();

    const u16 mctrla = 0x08A3U;
    const u16 mstatus = 0x08A5U;
    const u16 mbaud = 0x08A6U;
    const u16 maddr = 0x08A7U;
    const u16 sctrla = 0x08A9U;
    const u16 sstatus = 0x08ABU;
    const u16 saddr = 0x08ACU;

    // Slave enabled with address 0x42
    bus.write_data(saddr, static_cast<u8>(0x42U << 1U));
    bus.write_data(sctrla, 0x01U);

    // Master read transaction
    bus.write_data(mctrla, 0x01U);
    bus.write_data(mstatus, 0x01U); // IDLE
    bus.write_data(mbaud, 10U);
    bus.write_data(maddr, static_cast<u8>((0x42U << 1U) | 0x01U));

    // Advance past address byte (270 cycles @ MBAUD=10) into read_data phase
    bus.tick_peripherals(400U);
    CHECK((bus.read_data(mstatus) & 0x80U) != 0U); // RIF set (contracted 400-cycle timing)

    // Verify master releases SDA during read_data bits (PA2 on default PORTMUX)
    bus.write_data(mstatus, 0x80U); // clear RIF / CLKHOLD to start next read
    bus.tick_peripherals(20U);
    CHECK(machine.pin_mux().get_state_by_address(0x400U, 2U).owner == PinOwner::gpio);

    // Repeated START from slave active state re-enters address phase
    auto* twi = machine.peripherals_of_type<Twi8x>()[0];
    REQUIRE(twi != nullptr);
    twi->inject_bus_address(static_cast<u8>(0x42U << 1U));
    CHECK((bus.read_data(sstatus) & 0x01U) != 0U); // AP
    // Simulate a second START (SCL high, SDA falling) while slave is already addressed
    machine.pin_mux().update_pin_by_address(0x400U, 3U, PinOwner::external, true, true);
    machine.pin_mux().update_pin_by_address(0x400U, 2U, PinOwner::external, true, true);
    twi->tick(1U);
    machine.pin_mux().update_pin_by_address(0x400U, 2U, PinOwner::external, true, false);
    twi->tick(1U);
    CHECK((bus.read_data(sstatus) & 0x01U) != 0U); // Still AP, reset to addr phase
    CHECK((bus.read_data(sstatus) & 0x80U) == 0U); // DIF cleared by Sr
}

TEST_CASE("Wave M [USB]: EPTYPE encoding, SETUP clears STALLRQ, duplicate OUT ignored, IN ZLP toggles") {
    const auto& d = devices::atmega32u4.usbs[0];
    MemoryBus bus(devices::atmega32u4);
    Usb usb("USB", d);
    usb.set_memory_bus(&bus);
    bus.attach_peripheral(usb);
    usb.reset();

    bus.write_data(d.usbcon_address, 0x80U); // USBE

    // EP1 as Isochronous OUT (EPTYPE=01, EPDIR=0 -> 0x40): writes to UEDATX must NOT be allowed as IN
    bus.write_data(d.uenum_address, 1U);
    bus.write_data(d.ueconx_address, 0x01U); // EPEN
    bus.write_data(d.uecfg0x_address, 0x40U); // Isochronous OUT
    bus.write_data(d.uecfg1x_address, 0x32U); // 64B, ALLOC
    bus.write_data(d.uedatx_address, 0x5AU);
    CHECK(bus.read_data(d.uebclx_address) == 0U);

    // EP0: SETUP clears STALLRQ
    bus.write_data(d.uenum_address, 0U);
    bus.write_data(d.ueconx_address, 0x21U); // EPEN | STALLRQ
    CHECK((bus.read_data(d.ueconx_address) & d.ueconx_stallrq_mask) != 0U);
    Usb::SetupPacket setup{0x00U, 0x05U, 1U, 0U, 0U};
    usb.simulate_setup_packet(setup);
    CHECK((bus.read_data(d.ueconx_address) & d.ueconx_stallrq_mask) == 0U);

    // EP2: Bulk OUT duplicate data-toggle does not overwrite bank
    bus.write_data(d.uenum_address, 2U);
    bus.write_data(d.ueconx_address, 0x01U);
    bus.write_data(d.uecfg0x_address, 0x80U); // Bulk OUT (EPTYPE=10, EPDIR=0)
    bus.write_data(d.uecfg1x_address, 0x32U);
    const u8 first_payload[2] = {0x11U, 0x22U};
    const u8 dup_payload[2] = {0xAAU, 0xBBU};
    usb.simulate_out_packet(2U, false, first_payload);
    // Clear busy flag by simulating firmware read release so duplicate check is exercised cleanly
    bus.write_data(d.ueintx_address, 0x7BU); // W0C FIFOCON + RXOUTI
    // Send duplicate with same PID (false, since expected toggle is now true)
    usb.simulate_out_packet(2U, false, dup_payload);
    CHECK((bus.read_data(d.ueintx_address) & d.ueintx_rxouti_mask) == 0U);

    // EP0 IN ZLP toggles data_toggle cleanly without crashing or dropping TXINI
    bus.write_data(d.uenum_address, 0U);
    for (int i = 0; i < 8; ++i) (void)bus.read_data(d.uedatx_address);
    bus.write_data(d.ueintx_address, static_cast<u8>(~d.ueintx_rxstpi_mask));
    CHECK((bus.read_data(d.ueintx_address) & d.ueintx_txini_mask) != 0U);
    usb.simulate_in_token(0U);
    CHECK((bus.read_data(d.ueintx_address) & d.ueintx_txini_mask) != 0U);
}

TEST_CASE("Wave M [LIN]: TX transitions SyncBreak->Data and defers LTXOK until shift completes") {
    const auto d = make_lin_desc();
    LinUART lin(d);
    lin.reset();

    // LENA=1 (0x08), LCMD=001 TX (0x01), LCONF=00 (2-byte frame)
    lin.write(0x00C8U, 0x09U);
    lin.write(0x00CBU + 1U, 0x00U); // LINBTR = 0 -> default 32
    lin.write(0x00CFU, 0x11U);
    lin.write(0x00CFU, 0x22U);

    // LTXOK must NOT be set synchronously before tick() finishes shifting
    CHECK((lin.read(0x00C9U) & d.linsir_ltxok_mask) == 0U);
    CHECK((lin.read(0x00C9U) & d.linsir_lbusy_mask) != 0U);

    // Tick enough cycles to shift out both 10-bit bytes (bit_duration=32 -> 320 cycles/byte)
    for (int i = 0; i < 40; ++i) lin.tick(32U);
    CHECK((lin.read(0x00C9U) & d.linsir_ltxok_mask) != 0U);
    CHECK((lin.read(0x00C9U) & d.linsir_lbusy_mask) == 0U);
}

TEST_CASE("Wave M [CAN]: Bus-Off recovery re-enables ENASTB and RX respects IDEMSK/RTRMSK") {
    const auto& d = devices::at90can128.cans[0];
    CanBus can("CAN", d);
    can.reset();
    can.write(d.cangcon_address, 0x02U); // ENASTB

    // Drive into Bus-Off
    for (int i = 0; i < 40; ++i) can.simulate_bus_error();
    REQUIRE((can.read(d.cangsta_address) & 0x02U) != 0U); // BOFF
    REQUIRE((can.read(d.cangcon_address) & 0x02U) == 0U); // ENASTB cleared during BOFF

    // Wait 128 * 11 recessive bit times (large tick tests u64 boff_bit_cycles_)
    can.tick(1000000ULL);
    CHECK((can.read(d.cangsta_address) & 0x02U) == 0U); // BOFF cleared
    CHECK((can.read(d.cangcon_address) & 0x02U) != 0U); // ENASTB restored

    // RX respects RTRMSK (CANIDM4 bit 2) and RTRTAG (CANIDT4 bit 2)
    can.write(d.canpage_address, 0x00U);
    can.write(d.canidt_address + 3U, 0x24U);
    can.write(d.canidt_address + 2U, 0x60U);
    can.write(d.canidt_address + 0U, 0x00U); // RTRTAG=0 (data frame only)
    can.write(d.canidm_address + 3U, 0xFFU);
    can.write(d.canidm_address + 2U, 0xE0U);
    can.write(d.canidm_address + 0U, 0x05U); // RTRMSK=1 | IDEMSK=1
    can.write(d.cancdmob_address, 0x82U); // RX, DLC=2, IDE=0

    CanBus::CanMessage rtr_msg{};
    rtr_msg.id = 0x123U;
    rtr_msg.ide = false;
    rtr_msg.rtr = true;
    can.inject_message(rtr_msg);
    CHECK((can.read(d.canstmob_address) & 0x20U) == 0U); // RTR mismatch rejected

    rtr_msg.rtr = false;
    rtr_msg.data = {0xCA, 0xFE};
    can.inject_message(rtr_msg);
    CHECK((can.read(d.canstmob_address) & 0x20U) != 0U); // Data frame accepted
}

TEST_CASE("Wave M [TWI]: self-loopback does not deadlock on own SCL hold") {
    const auto* dev = DeviceCatalog::find("ATmega328P");
    REQUIRE(dev != nullptr);
    const auto& d = dev->twis[0];
    Machine machine(*dev);
    auto& bus = machine.bus();
    machine.reset();

    auto* twi = machine.peripherals_of_type<Twi>()[0];
    REQUIRE(twi != nullptr);
    twi->write(d.twar_address, 0x20U);
    twi->on_twi_match(0x20U); // Sets holding_scl_ = true
    twi->write(d.twcr_address, d.twen_mask | d.twsta_mask | d.twint_mask);
    twi->tick(500U);
    CHECK((twi->read(d.twsr_address) & 0xF8U) == 0x08U); // START completed without deadlock
}

TEST_CASE("Wave M [USI]: USITC in ext_mode does not double-clock and undriven pins read HIGH") {
    const auto d = make_usi_desc();
    DeviceDescriptor dev{};
    dev.sram_start = 0x100U;
    dev.sram_bytes = 256U;
    MemoryBus bus(dev);
    PinMux pm(6);
    pm.register_port(0x38U, 0U);
    bus.set_pin_mux(&pm);

    Usi usi("USI", d);
    usi.set_memory_bus(&bus);
    bus.attach_peripheral(usi);
    usi.reset();

    // USIWM0 (0x10) | USICS1 (0x08) = ext_mode pos edge, USICNT=0
    usi.write(d.usicr_address, 0x18U);
    usi.write(d.usisr_address, 0x00U);
    // Toggle via USITC without USICLK
    usi.write(d.usicr_address, 0x19U);
    usi.tick(4U);
    // Must have clocked exactly once (no double-clock from tick seeing the toggled SCL)
    CHECK((usi.read(d.usisr_address) & 0x0FU) == 1U);
    // Undriven SDA read as HIGH -> bit 0 shifted in as 1
    CHECK((usi.read(d.usidr_address) & 0x01U) == 0x01U);
}

TEST_CASE("Wave M [SPI8X]: 2-level RX FIFO in BUFEN mode") {
    const auto* dev = DeviceCatalog::find("ATmega4809");
    REQUIRE(dev != nullptr);
    const auto& d = dev->spis8x[0];
    Spi8x spi(d);
    spi.reset();

    spi.write(d.ctrlb_address, 0x80U); // BUFEN
    spi.write(d.ctrla_address, 0x21U); // MASTER | PRESC=4 | ENABLE
    spi.write(d.data_address, 0x11U);
    spi.tick(64U);
    spi.write(d.data_address, 0x22U);
    spi.tick(64U);

    // Two bytes in FIFO -> RXCIF set, BUFOVF NOT set
    CHECK((spi.read(d.intflags_address) & 0x80U) != 0U);
    CHECK((spi.read(d.intflags_address) & 0x01U) == 0U);

    // Third byte without reading -> BUFOVF set
    spi.write(d.data_address, 0x33U);
    spi.tick(64U);
    CHECK((spi.read(d.intflags_address) & 0x01U) != 0U);

    // First read pops byte 1, RXCIF stays set for byte 2
    (void)spi.read(d.data_address);
    CHECK((spi.read(d.intflags_address) & 0x80U) != 0U);
    // Second read pops byte 2, RXCIF clears
    (void)spi.read(d.data_address);
    CHECK((spi.read(d.intflags_address) & 0x80U) == 0U);
}

TEST_CASE("Wave M [IRCOM]: mapped_ranges preserves lower addresses when txplctrl/rxplctrl < ctrl") {
    IrcomDescriptor d{};
    d.ctrl_address = 0x08F0U;
    d.txplctrl_address = 0x08E8U;
    d.rxplctrl_address = 0x08ECU;
    Ircom ircom("IRCOM", d);
    const auto ranges = ircom.mapped_ranges();
    REQUIRE(ranges.size() == 1U);
    CHECK(ranges[0].begin == 0x08E8U);
    CHECK(ranges[0].end == 0x08F0U);
}

TEST_CASE("Wave M [HC05]: AT+RESET preserves pairing and AT+UART? reports configured stop/parity") {
    Hc05 a;
    Hc05 b;
    a.pair(&b);
    b.pair(&a);

    auto feed = [](Hc05& h, const char* cmd) {
        while (*cmd) h.rx_byte(static_cast<u8>(*cmd++));
    };
    auto drain = [](Hc05& h) {
        std::string s;
        while (h.has_tx_byte()) s.push_back(static_cast<char>(h.read_tx_byte()));
        return s;
    };

    feed(a, "AT+UART=38400,1,2\r\n");
    CHECK(drain(a).find("OK") != std::string::npos);
    feed(a, "AT+UART?\r\n");
    CHECK(drain(a).find("+UART:38400,1,2") != std::string::npos);

    feed(a, "AT+RESET\r\n");
    CHECK(drain(a).find("OK") != std::string::npos);
    CHECK(a.is_paired());
    CHECK(b.is_paired());
}

TEST_CASE("Wave M [VCD]: VcdWriter deduplicates consecutive NaN real values") {
    const auto tmp = std::filesystem::temp_directory_path() / "vioavr_wave_m_nan.vcd";
    std::filesystem::remove(tmp);
    {
        VcdWriter vcd(tmp.string());
        vcd.add_real_signal("nan_sig", "v1");
        vcd.write_header();
        const double qnan = std::numeric_limits<double>::quiet_NaN();
        vcd.next_timestamp(10);
        vcd.update_real_signal("v1", qnan);
        vcd.next_timestamp(20);
        vcd.update_real_signal("v1", qnan);
        vcd.next_timestamp(30);
        vcd.update_real_signal("v1", 1.5);
        vcd.flush();
    }
    std::ifstream ifs(tmp);
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    ifs.close();
    std::filesystem::remove(tmp);

    size_t nan_count = 0;
    size_t pos = 0;
    while ((pos = content.find("rnan v1", pos)) != std::string::npos) {
        ++nan_count;
        pos += 7;
    }
    CHECK(nan_count == 1U);
    CHECK(content.find("r1.5 v1") != std::string::npos);
}
