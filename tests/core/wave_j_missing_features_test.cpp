#include "doctest.h"
#include "vioavr/core/clkctrl.hpp"
#include "vioavr/core/devices/atmega4809.hpp"
#include "vioavr/core/hires.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/sigrow.hpp"
#include "vioavr/core/wex.hpp"

using namespace vioavr::core;

// ─── 1. AVR-Dx/Ex ClkCtrl ──────────────────────────────────────────────────

TEST_CASE("Wave J: ClkCtrl AVR-Dx/Ex mode supports 3-bit CLKSEL, OSCHF, PLL, and MCLKSTATUS") {
    ClkctrlDescriptor dx{};
    dx.ctrla_address        = 0x0060U;
    dx.ctrlb_address        = 0x0061U;
    dx.mclklock_address     = 0x0062U;
    dx.mclkstatus_address   = 0x0063U;
    dx.oschfctrla_address   = 0x0068U;
    dx.oschftune_address    = 0x0069U;
    dx.pllctrla_address     = 0x0070U;
    dx.xosc32kctrla_address = 0x0078U;
    dx.is_dx_ex             = true;

    ClkCtrl clk(dx, 4'000'000U);
    clk.reset();

    CHECK(clk.dx_ex_mode());
    // Default AVR-Dx/Ex: OSCHF FRQSEL=0x03 (4 MHz), no prescaler
    CHECK(clk.cpu_frequency_hz() == 4'000'000U);
    CHECK(clk.oschf_ready());
    CHECK(!clk.pll_ready());
    CHECK((clk.read(dx.mclkstatus_address) & ClkCtrl::OSCHFS_MASK) != 0U);

    // Switch OSCHF FRQSEL to 24 MHz (0x09 << 2) with AUTOTUNE=1
    clk.write(dx.oschfctrla_address, static_cast<u8>((0x09U << ClkCtrl::OSCHF_FRQSEL_SHIFT) | ClkCtrl::OSCHF_AUTOTUNE_MASK));
    CHECK(clk.cpu_frequency_hz() == 24'000'000U);
    CHECK(clk.oschf_autotune_enabled());

    // OSCHFTUNE read/write
    clk.write(dx.oschftune_address, 0x15U);
    CHECK(clk.read(dx.oschftune_address) == 0x15U);
    CHECK(clk.oschf_tune() == 0x15U);

    // PLLCTRLA: MULFAC=1 (2x), SOURCE=0 (OSCHF) -> 48 MHz & PLLS ready
    clk.write(dx.pllctrla_address, 0x01U);
    CHECK(clk.pll_ready());
    CHECK((clk.read(dx.mclkstatus_address) & ClkCtrl::PLLS_MASK) != 0U);
    CHECK(clk.pll_frequency_hz() == 48'000'000U);

    // 3-bit CLKSEL: select XOSCHF (0x04) with 16 MHz external clock
    clk.set_ext_clock_hz(16'000'000U);
    clk.write(dx.ctrla_address, 0x04U);
    CHECK(clk.clock_source() == ClkCtrl::ClockSource::xoschf);
    CHECK(clk.cpu_frequency_hz() == 16'000'000U);
    CHECK((clk.read(dx.mclkstatus_address) & ClkCtrl::XOSCHFS_MASK) != 0U);
}

TEST_CASE("Wave J: ClkCtrl classic megaAVR-0 preserves 2-bit CLKSEL and reset defaults") {
    ClkCtrl clk(devices::atmega4809.clkctrl, 20'000'000U);
    clk.reset();

    CHECK(!clk.dx_ex_mode());
    CHECK(clk.cpu_frequency_hz() == 3'333'333U);
    CHECK(clk.clock_source() == ClkCtrl::ClockSource::osc20m);
    CHECK((clk.read(devices::atmega4809.clkctrl.mclkstatus_address) & ClkCtrl::OSC20MS_MASK) != 0U);

    // Writing 0x04 wraps under 2-bit CLKSEL_MASK (0x03) back to osc20m
    clk.write(devices::atmega4809.clkctrl.ctrla_address, 0x04U);
    CHECK(clk.clock_source() == ClkCtrl::ClockSource::osc20m);
}

// ─── 2. Extended PortMux ───────────────────────────────────────────────────

TEST_CASE("Wave J: PortMux extended route registers read/write/reset and TCE0 routing") {
    PortMuxDescriptor desc{};
    desc.tcaroutea_address   = 0x05E0U;
    desc.cclroutea_address   = 0x05E1U;
    desc.acroutea_address    = 0x05E2U;
    desc.tcdroutea_address   = 0x05E3U;
    desc.tceroutea_address   = 0x05E4U;
    desc.spiroutea_address   = 0x05E5U;
    desc.twiroutea_address   = 0x05E6U;
    desc.usartrouteb_address = 0x05E7U;

    PortMux pm(desc);
    PinMux pin_mux(6U);
    pm.set_pin_mux(&pin_mux);
    pm.reset();

    CHECK(pm.mapped_ranges().size() == 8U);

    pm.write(desc.cclroutea_address, 0x12U);
    pm.write(desc.acroutea_address, 0x23U);
    pm.write(desc.tcdroutea_address, 0x34U);
    pm.write(desc.tceroutea_address, 0x02U); // Route TCE0 to port index 2
    pm.write(desc.spiroutea_address, 0x45U);
    pm.write(desc.twiroutea_address, 0x56U);
    pm.write(desc.usartrouteb_address, 0x67U);
    pm.write(desc.tcaroutea_address, 0x01U); // Different from tceroutea_

    CHECK(pm.read(desc.cclroutea_address) == 0x12U);
    CHECK(pm.read(desc.acroutea_address) == 0x23U);
    CHECK(pm.read(desc.tcdroutea_address) == 0x34U);
    CHECK(pm.read(desc.tceroutea_address) == 0x02U);
    CHECK(pm.read(desc.spiroutea_address) == 0x45U);
    CHECK(pm.read(desc.twiroutea_address) == 0x56U);
    CHECK(pm.read(desc.usartrouteb_address) == 0x67U);

    // drive_tce0_wo must use tceroutea_ (port 2), not tcaroutea_ (port 1)
    pm.drive_tce0_wo(0U, true, true);
    CHECK(pin_mux.get_state(2U, 0U).owner == PinOwner::timer);
    CHECK(pin_mux.get_state(2U, 0U).drive_level == true);
    CHECK(pin_mux.get_state(1U, 0U).owner == PinOwner::gpio);

    pm.reset();
    CHECK(pm.read(desc.cclroutea_address) == 0U);
    CHECK(pm.read(desc.tceroutea_address) == 0U);
    CHECK(pm.read(desc.usartrouteb_address) == 0U);
}

TEST_CASE("Wave J: PortMux drive_tce0_wo falls back to tcaroutea_ when tceroutea_address is 0") {
    PortMuxDescriptor desc{};
    desc.tcaroutea_address = 0x05E0U;

    PortMux pm(desc);
    PinMux pin_mux(6U);
    pm.set_pin_mux(&pin_mux);
    pm.reset();

    pm.write(desc.tcaroutea_address, 0x03U);
    pm.drive_tce0_wo(1U, true, true);
    CHECK(pin_mux.get_state(3U, 1U).owner == PinOwner::timer);
    CHECK(pin_mux.get_state(3U, 1U).drive_level == true);
}

// ─── 3. AVR-Ex WEX ─────────────────────────────────────────────────────────

TEST_CASE("Wave J: WEX buffered dead-time, pattern generation, and fault shutoff") {
    WexDescriptor desc{};
    desc.ctrl_address      = 0x0A80U;
    desc.dtboth_address    = 0x0A81U;
    desc.dtls_address      = 0x0A82U;
    desc.dths_address      = 0x0A83U;
    desc.dtbothbuf_address = 0x0A84U;
    desc.dtlsbuf_address   = 0x0A85U;
    desc.dthsbuf_address   = 0x0A86U;
    desc.outovdis_address  = 0x0A87U;
    desc.pgm_address       = 0x0A88U;
    desc.pgv_address       = 0x0A89U;
    desc.pgvbuf_address    = 0x0A8AU;
    desc.status_address    = 0x0A8BU;
    desc.faultctrl_address = 0x0A8CU;

    Wex wex("WEX0", desc);
    wex.reset();

    // Enable dead-time on channel 0
    wex.write(desc.ctrl_address, 0x01U);

    // Buffered dead-time and PGV should latch on on_update()
    wex.write(desc.dtbothbuf_address, 4U);
    wex.write(desc.pgvbuf_address, 0x02U);
    CHECK((wex.read(desc.status_address) & (Wex::STATUS_DTLSBUFV_MASK | Wex::STATUS_DTHSBUFV_MASK | Wex::STATUS_PGVBUFV_MASK)) != 0U);
    CHECK(wex.dt_both() == 0U);
    CHECK(wex.pgv() == 0U);

    wex.on_update();
    CHECK(wex.dt_both() == 4U);
    CHECK(wex.dt_ls() == 4U);
    CHECK(wex.dt_hs() == 4U);
    CHECK(wex.pgv() == 0x02U);
    CHECK((wex.read(desc.status_address) & (Wex::STATUS_DTLSBUFV_MASK | Wex::STATUS_DTHSBUFV_MASK | Wex::STATUS_PGVBUFV_MASK)) == 0U);

    // Transition on ch0 arms 4-cycle dead-time blanking
    wex.set_wo_level(0U, true);
    CHECK(!wex.get_output_level(0U, true));
    wex.tick(3U);
    CHECK(!wex.get_output_level(0U, true));
    wex.tick(1U);
    CHECK(wex.get_output_level(0U, true));

    // Pattern generation override on ch1
    wex.write(desc.pgm_address, 0x02U);
    CHECK(wex.get_output_level(1U, false) == true);

    // Fault shutoff overrides ch0 and ch1 unless OUTOVDIS masks the channel
    wex.trigger_fault(true);
    CHECK(wex.fault_active());
    CHECK(!wex.get_output_level(0U, true));
    CHECK(!wex.get_output_level(1U, true));

    // OUTOVDIS masks ch1 from fault shutoff
    wex.write(desc.outovdis_address, 0x02U);
    CHECK(wex.get_output_level(1U, false) == true);

    // W1C clears FAULT flag
    wex.write(desc.status_address, Wex::STATUS_FAULT_MASK);
    CHECK(!wex.fault_active());
    CHECK(wex.get_output_level(0U, true) == true);
}

// ─── 4. XMEGA HIRES ────────────────────────────────────────────────────────

TEST_CASE("Wave J: HIRES CTRLA resolution multiplier for TC0 and TC1") {
    HiresDescriptor desc{0x0890U};
    Hires hires("HIRESC", desc);
    hires.reset();

    CHECK(hires.resolution_multiplier(0U) == 1U);
    CHECK(hires.resolution_multiplier(1U) == 1U);
    CHECK(!hires.hrplus_enabled());

    hires.write(desc.ctrla_address, Hires::HREN0_MASK);
    CHECK(hires.resolution_multiplier(0U) == 4U);
    CHECK(hires.resolution_multiplier(1U) == 1U);

    hires.write(desc.ctrla_address, static_cast<u8>(Hires::HREN0_MASK | Hires::HREN1_MASK | Hires::HRPLUS_MASK));
    CHECK(hires.resolution_multiplier(0U) == 4U);
    CHECK(hires.resolution_multiplier(1U) == 4U);
    CHECK(hires.hrplus_enabled());
    CHECK(hires.read(desc.ctrla_address) == 0x07U);

    hires.reset();
    CHECK(hires.resolution_multiplier(0U) == 1U);
    CHECK(hires.resolution_multiplier(1U) == 1U);
}

// ─── 5. SigRow / UserRow ───────────────────────────────────────────────────

TEST_CASE("Wave J: SigRow is read-only with device ID and calibration bytes") {
    SigRowDescriptor desc{};
    desc.base_address = 0x1100U;
    desc.device_id    = {0x1EU, 0x96U, 0x51U};
    desc.tempsense0   = 0x2AU;
    desc.tempsense1   = 0xB3U;
    desc.osc16err3v   = 0x01U;
    desc.osc16err5v   = 0x02U;
    desc.osc20err3v   = 0x03U;
    desc.osc20err5v   = 0x04U;

    SigRow sigrow(desc);
    CHECK(sigrow.read(0x1100U) == 0x1EU);
    CHECK(sigrow.read(0x1101U) == 0x96U);
    CHECK(sigrow.read(0x1102U) == 0x51U);
    CHECK(sigrow.read(0x1120U) == 0x2AU);
    CHECK(sigrow.read(0x1121U) == 0xB3U);
    CHECK(sigrow.read(0x1122U) == 0x01U);
    CHECK(sigrow.read(0x1123U) == 0x02U);
    CHECK(sigrow.read(0x1124U) == 0x03U);
    CHECK(sigrow.read(0x1125U) == 0x04U);

    // Writes must be ignored and reset must preserve factory bytes
    sigrow.write(0x1100U, 0xAAU);
    sigrow.reset();
    CHECK(sigrow.read(0x1100U) == 0x1EU);
}

TEST_CASE("Wave J: UserRow is read/write and reset-preserving") {
    UserRowDescriptor desc{0x1300U, 32U};
    UserRow urow(desc);

    CHECK(urow.size() == 32U);
    CHECK(urow.read(0x1300U) == 0xFFU);

    urow.write(0x1300U, 0x42U);
    urow.write(0x131FU, 0x99U);
    CHECK(urow.read(0x1300U) == 0x42U);
    CHECK(urow.read(0x131FU) == 0x99U);

    urow.reset();
    CHECK(urow.read(0x1300U) == 0x42U);
    CHECK(urow.read(0x131FU) == 0x99U);
}
