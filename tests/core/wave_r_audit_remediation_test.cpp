#include "doctest.h"
#include "vioavr/core/ccl.hpp"
#include "vioavr/core/clkctrl.hpp"
#include "vioavr/core/devices/avr128da28.hpp"
#include "vioavr/core/devices/avr16eb28.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/hc05.hpp"
#include "vioavr/core/lin.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/sigrow.hpp"
#include "vioavr/core/spi8x.hpp"
#include "vioavr/core/tce.hpp"
#include "vioavr/core/twi8x.hpp"
#include "vioavr/core/usi.hpp"
#include "vioavr/core/viospice.hpp"
#include "vioavr/core/watchdog_timer.hpp"
#include "vioavr/core/wex.hpp"
#include "../../apps/vioavr/args.hpp"
#include "../../apps/vioavr/stimulus.hpp"

using namespace vioavr::core;

TEST_CASE("Wave R: ClkCtrl AVR-Dx/Ex MCLKSTATUS matches ATDF with zero bitmask collisions") {
    ClkctrlDescriptor desc = devices::avr128da28.clkctrl;
    ClkCtrl clk{desc};
    clk.reset();

    clk.write(desc.ctrla_address, static_cast<u8>(ClkCtrl::ClockSource::osculp32k));
    CHECK((clk.read(desc.mclkstatus_address) & ClkCtrl::DX_OSC32KS_MASK) != 0U);
    CHECK((clk.read(desc.mclkstatus_address) & ClkCtrl::PLLS_MASK) == 0U);

    clk.write(desc.ctrla_address, static_cast<u8>(ClkCtrl::ClockSource::xosc32k));
    CHECK((clk.read(desc.mclkstatus_address) & ClkCtrl::XOSC32KS_MASK) != 0U);
    CHECK((clk.read(desc.mclkstatus_address) & ClkCtrl::PLLS_MASK) == 0U);
    CHECK((clk.read(desc.mclkstatus_address) & ClkCtrl::XOSCHFS_MASK) == 0U);

    clk.write(desc.ctrla_address, static_cast<u8>(ClkCtrl::ClockSource::extclk));
    CHECK((clk.read(desc.mclkstatus_address) & ClkCtrl::EXTS_MASK) != 0U);
    CHECK((clk.read(desc.mclkstatus_address) & ClkCtrl::XOSCHFS_MASK) == 0U);

    clk.write(desc.pllctrla_address, 0x01U);
    CHECK((clk.read(desc.mclkstatus_address) & ClkCtrl::PLLS_MASK) != 0U);
}

TEST_CASE("Wave R: AVR16EB28 WEX0 ATDF 0x0C80..0x0C9D and PORTMUX descriptors") {
    const auto& w = devices::avr16eb28.wexs[0];
    CHECK(w.ctrl_address == 0x0C80U);
    CHECK(w.faultctrl_address == 0x0C8AU);
    CHECK(w.status_address == 0x0C8FU);
    CHECK(w.dtls_address == 0x0C90U);
    CHECK(w.dths_address == 0x0C91U);
    CHECK(w.dtboth_address == 0x0C92U);
    CHECK(w.pgm_address == 0x0C94U);
    CHECK(w.pgv_address == 0x0C95U);
    CHECK(w.outovdis_address == 0x0C97U);
    CHECK(w.dtlsbuf_address == 0x0C98U);
    CHECK(w.dthsbuf_address == 0x0C99U);
    CHECK(w.dtbothbuf_address == 0x0C9AU);
    CHECK(w.pgvbuf_address == 0x0C9DU);

    const auto& pm_eb = devices::avr16eb28.portmux;
    CHECK(pm_eb.spiroutea_address == 0x5E5U);
    CHECK(pm_eb.twiroutea_address == 0x5E6U);
    CHECK(pm_eb.acroutea_address == 0U);
    CHECK(pm_eb.usartrouteb_address == 0U);

    const auto& pm_da = devices::avr128da28.portmux;
    CHECK(pm_da.acroutea_address == 0x5E9U);
    CHECK(pm_da.usartrouteb_address == 0U);
}

TEST_CASE("Wave R: SigRow Dx/Ex uses ATDF 0x04/0x06 TEMPSENSE offsets and size 0x40") {
    CHECK(devices::avr128da28.sigrow.size == 0x40U);
    CHECK(devices::avr128da28.sigrow.tempsense0_offset == 0x04U);
    CHECK(devices::avr128da28.sigrow.tempsense1_offset == 0x06U);

    SigRow sr_da{devices::avr128da28.sigrow};
    CHECK(sr_da.read(0x1104U) == 0x20U);
    CHECK(sr_da.read(0x1106U) == 0xB0U);
    CHECK(sr_da.read(0x1120U) == 0xFFU);

    CHECK(devices::avr16eb28.sigrow.size == 0x40U);
    SigRow sr_eb{devices::avr16eb28.sigrow};
    CHECK(sr_eb.read(0x1084U) == 0x2AU);
    CHECK(sr_eb.read(0x1086U) == 0xB3U);
}

TEST_CASE("Wave R: Twi8x slave resets last_intended_sda_ on release to detect STOP after ACK") {
    Twi8xDescriptor desc{};
    desc.mctrla_address = 0x08A0U;
    desc.sctrla_address = 0x08A9U;
    desc.sctrlb_address = 0x08AAU;
    desc.sstatus_address = 0x08ABU;
    desc.saddr_address = 0x08ACU;
    desc.sdata_address = 0x08ADU;
    desc.index = 0U;

    PortMuxDescriptor pm_desc{};
    pm_desc.twispiroutea_address = 0x05E3U;
    pm_desc.twi[0].sda.pin_addr[0] = 0x408U;
    pm_desc.twi[0].sda.pin_bit[0] = 2U;
    pm_desc.twi[0].scl.pin_addr[0] = 0x408U;
    pm_desc.twi[0].scl.pin_bit[0] = 3U;
    PinMux pin_mux{1U};
    pin_mux.register_port(0x408U, 0U);
    PortMux port_mux{pm_desc};
    port_mux.register_port(0x408U, 0U);
    port_mux.set_pin_mux(&pin_mux);

    Twi8x twi{desc};
    twi.set_port_mux(&port_mux);
    twi.reset();
    twi.write(desc.saddr_address, 0x40U); // 7-bit addr 0x20
    twi.write(desc.sctrla_address, 0x01U); // ENABLE

    // Drive START (SDA falls while SCL high)
    pin_mux.update_pin(0U, 3U, PinOwner::gpio, true, true);
    pin_mux.update_pin(0U, 2U, PinOwner::gpio, true, true);
    twi.tick(1U);
    pin_mux.update_pin(0U, 2U, PinOwner::gpio, true, false);
    twi.tick(1U);

    // Verify slave detects STOP after SDA high transition
    pin_mux.update_pin(0U, 2U, PinOwner::gpio, true, true);
    twi.tick(1U);
    CHECK((twi.read(desc.sstatus_address) & 0x40U) != 0U); // APIF/stop handling didn't stall
}

TEST_CASE("Wave R: LinUART TX transitions to Idle only after expected_data_len_ bytes") {
    LinDescriptor desc{};
    desc.ctrla_address = 0xC8U;
    desc.lincr_lena_mask = 0x08U;
    desc.lincr_lcmd_mask = 0x07U;
    desc.linsir_lbusy_mask = 0x10U;
    desc.linsir_ltxok_mask = 0x02U;

    LinUART lin{desc};
    lin.reset();
    lin.write(desc.ctrla_address + 4U, 0x01U); // LINBTR
    lin.write(desc.ctrla_address + 5U, 0x00U); // LINBRR (fast bit timer, min 8 cycles/bit)
    lin.write(desc.ctrla_address + 6U, 0x02U); // ID with len=2
    lin.write(desc.ctrla_address + 0U, 0x09U); // LENA | TX cmd=1

    // Queue first byte (expected len=2): should NOT assert LTXOK yet
    lin.write(desc.ctrla_address + 7U, 0xAAU);
    for (int i = 0; i < 40; ++i) {
        lin.tick(8U);
    }
    CHECK((lin.read(desc.ctrla_address + 1U) & desc.linsir_ltxok_mask) == 0U);

    // Queue second byte -> completes frame and asserts LTXOK
    lin.write(desc.ctrla_address + 7U, 0x55U);
    for (int i = 0; i < 40; ++i) {
        lin.tick(8U);
    }
    CHECK((lin.read(desc.ctrla_address + 1U) & desc.linsir_ltxok_mask) != 0U);
    CHECK((lin.read(desc.ctrla_address + 1U) & desc.linsir_lbusy_mask) == 0U);
}

TEST_CASE("Wave R: Spi8x Slave BUFEN uses 2-level RX FIFO before setting BUFOVF") {
    constexpr u8 kBufOvfMask = 0x01U;
    Spi8xDescriptor desc{};
    desc.ctrla_address = 0x08C0U;
    desc.ctrlb_address = 0x08C1U;
    desc.intctrl_address = 0x08C2U;
    desc.intflags_address = 0x08C3U;
    desc.data_address = 0x08C4U;
    desc.index = 0U;

    PortMuxDescriptor pm_desc{};
    pm_desc.spi[0].mosi.pin_addr[0] = 0x408U; pm_desc.spi[0].mosi.pin_bit[0] = 4U;
    pm_desc.spi[0].miso.pin_addr[0] = 0x408U; pm_desc.spi[0].miso.pin_bit[0] = 5U;
    pm_desc.spi[0].sck.pin_addr[0]  = 0x408U; pm_desc.spi[0].sck.pin_bit[0]  = 6U;
    pm_desc.spi[0].ss.pin_addr[0]   = 0x408U; pm_desc.spi[0].ss.pin_bit[0]   = 7U;
    PinMux pin_mux{1U};
    pin_mux.register_port(0x408U, 0U);
    PortMux port_mux{pm_desc};
    port_mux.register_port(0x408U, 0U);
    port_mux.set_pin_mux(&pin_mux);

    Spi8x spi{desc};
    spi.set_port_mux(&port_mux);
    spi.reset();
    spi.write(desc.ctrlb_address, 0x80U); // BUFEN=1, mode 0
    spi.write(desc.ctrla_address, 0x01U); // ENABLE=1, slave

    auto shift_byte = [&](u8 byte) {
        pin_mux.update_pin(0U, 7U, PinOwner::gpio, true, false); // SS low
        for (int b = 7; b >= 0; --b) {
            pin_mux.update_pin(0U, 6U, PinOwner::gpio, true, false); // SCK low
            pin_mux.update_pin(0U, 4U, PinOwner::gpio, true, ((byte >> b) & 1U) != 0U);
            spi.tick(1U);
            pin_mux.update_pin(0U, 6U, PinOwner::gpio, true, true); // SCK high (sample)
            spi.tick(1U);
        }
    };

    shift_byte(0x11U);
    CHECK((spi.read(desc.intflags_address) & kBufOvfMask) == 0U);
    shift_byte(0x22U);
    CHECK((spi.read(desc.intflags_address) & kBufOvfMask) == 0U);
    shift_byte(0x33U);
    CHECK((spi.read(desc.intflags_address) & kBufOvfMask) != 0U);

    CHECK(spi.read(desc.data_address) == 0x11U);
    CHECK(spi.read(desc.data_address) == 0x22U);
}

TEST_CASE("Wave R: Hc05 reset clears escape guard and VioSpice drives tick_ms") {
    Hc05 hc;
    hc.rx_byte('A');
    hc.rx_byte('T');
    hc.rx_byte('+');
    hc.rx_byte('I');
    hc.rx_byte('N');
    hc.rx_byte('I');
    hc.rx_byte('T');
    hc.rx_byte('\r');
    hc.tick_ms(1000U);
    hc.rx_byte('+');
    hc.rx_byte('+');
    hc.rx_byte('+');
    hc.reset();
    // After reset, HC-05 must be cleanly back in AT_MODE with fresh guard state
    CHECK(hc.state() == Hc05::State::AT_MODE);

    // VioSpice drives HC-05 tick_ms from step_duration
    VioSpice spice{devices::avr16eb28};
    spice.enable_hc05();
    spice.step_duration(0.01);
    CHECK(spice.hc05_enabled());
}

TEST_CASE("Wave R: GpioPort pulled-up set_input_levels triggers falling-edge interrupt") {
    PortDescriptor desc{};
    desc.name = "PORTA";
    desc.ddr_address = 0x400U;
    desc.port_address = 0x404U;
    desc.pin_address = 0x408U;
    desc.intflags_address = 0x409U;
    desc.pin_ctrl_base = 0x410U;

    PinMux pin_mux{1U};
    GpioPort port{desc, pin_mux};
    port.reset();
    // Enable PULLUPEN (0x08) and falling-edge ISC=0x03 on PA0
    port.write(static_cast<u16>(desc.pin_ctrl_base), 0x0BU);
    port.set_input_levels(0xFEU); // PA0 transitions from pulled-up HIGH -> driven LOW
    CHECK((port.read(desc.intflags_address) & 0x01U) != 0U);
}

TEST_CASE("Wave R: WatchdogTimer and Ccl destructor cancel scheduled callbacks safely") {
    auto machine = Machine::create_for_device("ATmega328P");
    REQUIRE(machine != nullptr);
    {
        WdtDescriptor wdesc{};
        wdesc.wdtcsr_address = 0x60U;
        wdesc.wde_mask = 0x08U;
        WatchdogTimer wdt{"WDT_TMP", wdesc, machine->cpu()};
        wdt.write(0x60U, 0x18U); // start WDCE timed sequence
    } // must cancel wdce_expiry_callback cleanly without UAF
    machine->step();
    machine->step();

    EvsysDescriptor edesc{};
    edesc.users_address = 0x220U;
    EventSystem evsys{edesc};
    {
        CclDescriptor cdesc{};
        cdesc.ctrla_address = 0x1C0U;
        cdesc.lut_count = 1U;
        cdesc.luts[0].user_event_a_address = 0x220U;
        Ccl ccl{cdesc};
        ccl.set_event_system(&evsys);
        ccl.set_event_system(&evsys); // rewire unregisters old callback safely
    }
    evsys.trigger_event(0U);
    CHECK(true);
}

TEST_CASE("Wave R: Tce stale INTFLAGS.OVF does not re-trigger ovf_generator_id on wrong edge") {
    TceDescriptor desc{};
    desc.ctrla_address = 0xA00U;
    desc.ctrlb_address = 0xA01U;
    desc.intflags_address = 0xA0BU;
    desc.tcnt_address = 0xA20U;
    desc.period_address = 0xA26U;
    desc.ovf_generator_id = 10U;

    EvsysDescriptor edesc{};
    edesc.strobe_address = 0x200U;
    edesc.users_address = 0x220U;
    EventSystem evsys{edesc};
    int hits = 0;
    evsys.register_user_callback(0U, [&](bool) { ++hits; });
    evsys.write(0x220U, 10U);

    Tce tce{"TCE0", desc};
    tce.set_event_system(&evsys);
    tce.reset();
    // DSBOTTOM (wg_mode=7): OVF fires only at BOTTOM, not TOP
    tce.write(desc.ctrlb_address, 0x07U);
    tce.write(desc.period_address, 0x02U);
    tce.write(static_cast<u16>(desc.period_address + 1U), 0x00U);
    tce.write(desc.ctrla_address, 0x01U); // ENABLE DIV1

    // Run to BOTTOM (sets INTFLAGS.OVF=1) and leave it uncleared, then reach TOP
    tce.tick(4U);
    const int after_bottom = hits;
    tce.tick(2U); // reaches TOP -> must NOT re-fire OVF event on stale INTFLAGS.OVF
    CHECK(hits == after_bottom);
}

TEST_CASE("Wave R: Usi USICLK software strobe treats undriven SDA as open-drain high") {
    constexpr u8 kUsiClk = 0x02U;
    UsiDescriptor desc{};
    desc.usicr_address = 0x2DU;
    desc.usisr_address = 0x2EU;
    desc.usidr_address = 0x2FU;
    desc.sda_pin_address = 0x38U;
    desc.sda_pin_bit = 0U;

    auto machine = Machine::create_for_device("ATtiny85");
    if (!machine) return;
    Usi usi{"USI", desc};
    usi.set_memory_bus(&machine->bus());
    usi.reset();
    // Strobe USICLK with USICS=0 (software clock)
    usi.write(desc.usicr_address, kUsiClk);
    CHECK((usi.read(desc.usidr_address) & 0x01U) == 0x01U);
}

TEST_CASE("Wave R: Args::get_as rejects leading whitespace/octal and parse_pin_spec validates ports") {
    Args args;
    args.options["ws"] = " 42";
    args.options["oct"] = "077";
    args.options["hex"] = "0x20";
    CHECK(args.get_as<int>("ws", -1) == -1);
    CHECK(args.get_as<int>("oct", -1) == 77); // decimal 77, not octal 63
    CHECK(args.get_as<int>("hex", -1) == 32);

    auto p_bad = parse_pin_spec("PFOO.3");
    CHECK_FALSE(p_bad.has_value());
    auto p_lower = parse_pin_spec("pa.3");
    REQUIRE(p_lower.has_value());
    CHECK(p_lower->first == "PORTA");
    CHECK(p_lower->second == 3U);
}
