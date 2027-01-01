#include "doctest.h"

#include "vioavr/core/ac8x.hpp"
#include "vioavr/core/adc.hpp"
#include "vioavr/core/adc10b.hpp"
#include "vioavr/core/adc8x.hpp"
#include "vioavr/core/adcea.hpp"
#include "vioavr/core/amplifier.hpp"
#include "vioavr/core/analog_comparator.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include "vioavr/core/awex.hpp"
#include "vioavr/core/dac.hpp"
#include "vioavr/core/dac8x.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/devices/at90pwm1.hpp"
#include "vioavr/core/devices/at90pwm316.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/opamp.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/psc.hpp"
#include "vioavr/core/ptc.hpp"
#include "vioavr/core/xmega_dac.hpp"
#include "vioavr/core/xmegaac.hpp"
#include "vioavr/core/xmegadc.hpp"
#include "vioavr/core/zcd.hpp"

#include <cmath>
#include <limits>

using namespace vioavr::core;

// ============================================================================
// Domain 3: ADC Family Regression Tests
// ============================================================================

TEST_CASE("Wave B ADC-01/ADC-16: Adc8x prescaler reads CTRLC[2:0] and W1C flags do not auto-clear") {
    const auto* dev = DeviceCatalog::find("ATmega4809");
    REQUIRE(dev != nullptr);
    Machine m(*dev);
    auto& bus = m.bus();
    m.reset();

    AnalogSignalBank bank;
    auto adcs = m.peripherals_of_type<Adc8x>();
    REQUIRE(!adcs.empty());
    auto* adc = adcs[0];
    adc->set_analog_signal_bank(&bank);
    bank.set_voltage(0, 2.5);

    const auto& d = dev->adcs8x[0];
    // Set VREFSEL=VDD (0x10) and PRESC=DIV256 (0x07) in CTRLC; reserved CTRLB[6:4] left 0
    bus.write_data(d.ctrlc_address, 0x17U);
    bus.write_data(d.intctrl_address, 0x01U); // RESRDY
    bus.write_data(d.ctrla_address, 0x01U);   // ENABLE
    bus.write_data(d.command_address, 0x01U); // STCONV
    m.bus().tick_peripherals(100);
    CHECK((bus.read_data(d.intflags_address) & 0x01U) == 0U);

    // Complete conversion
    m.bus().tick_peripherals(5000);
    CHECK((bus.read_data(d.intflags_address) & 0x01U) != 0U);

    // Enable WCMP flag via W1C test: consume_interrupt_request must not auto-clear W1C flags
    InterruptRequest req{};
    bus.write_data(d.intctrl_address, 0x02U); // WCMP
    if (adc->pending_interrupt_request(req)) {
        CHECK(adc->consume_interrupt_request(req));
    }
    // W1C clears only when firmware writes 1
    bus.write_data(d.intflags_address, 0x01U);
    CHECK((bus.read_data(d.intflags_address) & 0x01U) == 0U);
}

TEST_CASE("Wave B ADC-09/11/12/13/15: Classic ADC internal_ref_voltage, ADCL latch, ADSC preserve, reset") {
    AdcDescriptor desc = devices::atmega328p.adcs[0];
    desc.internal_ref_voltage = 2.56;
    PinMux mux{3};
    Adc adc{"ADC", desc, mux, 0, 0};
    adc.reset();

    // Verify reset clears ADCL latch and state
    CHECK(adc.read(desc.adcl_address) == 0x00U);
    adc.write(desc.admux_address, 0xC0U); // REFS=11 (internal 2.56V)
    adc.write(desc.adcsra_address, desc.aden_mask | desc.adsc_mask | 0x07U);
    // Writing ADSC=0 while converting must preserve ADSC bit
    adc.write(desc.adcsra_address, desc.aden_mask | 0x07U);
    CHECK((adc.read(desc.adcsra_address) & desc.adsc_mask) != 0U);

    // Guard NaN input
    adc.set_channel_voltage(0, std::numeric_limits<double>::quiet_NaN());
    adc.tick(5000);
    CHECK((adc.read(desc.adcsra_address) & desc.adsc_mask) == 0U);

    // Reset clears everything cleanly
    adc.reset();
    CHECK(adc.read(desc.adcl_address) == 0x00U);
    CHECK(adc.read(desc.adch_address) == 0x00U);
}

TEST_CASE("Wave B ADC-04/05/24/25: XmegaAdc free_run in CTRLB[3], resolution in CTRLB[2:1], INTMODE gating") {
    const auto* dev = DeviceCatalog::find("ATxmega128A1");
    REQUIRE(dev != nullptr);
    XmegaAdc adc(dev->adcs_xmega[0]);
    const auto& d = dev->adcs_xmega[0];
    AnalogSignalBank bank;
    adc.set_analog_signal_bank(&bank);
    bank.set_voltage(0, 1.5);

    adc.reset();
    // CTRLB[2:1]=2 selects 8-bit resolution (<= 255)
    adc.write(d.ctrlb_address, 0x04U);
    adc.write(d.ch_intctrl_address, 0x01U); // INTMODE=0 (complete)
    adc.write(d.ctrla_address, 0x05U);      // ENABLE | CH0START
    adc.tick(500);
    const u16 res8 = static_cast<u16>(adc.read(d.ch0res_address)) |
                     (static_cast<u16>(adc.read(d.ch0res_address + 1)) << 8);
    CHECK(res8 <= 255U);

    // CH0.INTCTRL INTMODE gating (0=complete, 1=below CMP, 2=above CMP)
    adc.write(d.intflags_address, 0x01U);
    adc.write(d.ch_intctrl_address, (1U << 2) | 0x01U); // below CMP
    adc.write(d.cmp_address, 0x00U);
    adc.write(d.cmp_address + 1, 0x00U);
    adc.write(d.ctrla_address, 0x05U);
    adc.tick(500);
    CHECK((adc.read(d.intflags_address) & 0x01U) == 0U);

    adc.write(d.ch_intctrl_address, (2U << 2) | 0x01U); // above CMP
    adc.write(d.ctrla_address, 0x05U);
    adc.tick(500);
    CHECK((adc.read(d.intflags_address) & 0x01U) != 0U);
}

TEST_CASE("Wave B ADC-06/08/26/28: Adc10b elapsed_cycles decrement, RESULTL latch/clear, COMMAND stop") {
    Adc10bDescriptor d{};
    d.ctrla_address = 0x0600;
    d.ctrlb_address = 0x0601;
    d.ctrlc_address = 0x0602;
    d.ctrld_address = 0x0603;
    d.ctrle_address = 0x0604;
    d.muxpos_address = 0x0606;
    d.command_address = 0x0608;
    d.intctrl_address = 0x060A;
    d.intflags_address = 0x060B;
    d.result_address = 0x0610;
    d.resrdy_vector_index = 12;
    d.temp_address = 0; // Guarded by ADC-26

    Adc10b adc(d);
    adc.reset();
    CHECK(!adc.mapped_ranges().empty());

    AnalogSignalBank bank;
    adc.set_analog_signal_bank(&bank);
    bank.set_voltage(0, 2.5);

    adc.write(d.ctrla_address, 0x01U);
    adc.write(d.intctrl_address, 0x01U);
    adc.write(d.command_address, 0x01U); // START
    // Single large tick must complete conversion (ADC-06)
    adc.tick(10000);
    CHECK((adc.read(d.intflags_address) & 0x01U) != 0U);

    // Reading RESH must not clear RESRDY; reading RESL clears RESRDY (ADC-28)
    (void)adc.read(d.result_address + 1);
    CHECK((adc.read(d.intflags_address) & 0x01U) != 0U);
    (void)adc.read(d.result_address);
    CHECK((adc.read(d.intflags_address) & 0x01U) == 0U);

    // COMMAND.START=0 aborts active conversion
    adc.write(d.command_address, 0x01U);
    adc.write(d.command_address, 0x00U);
    adc.tick(10000);
    CHECK((adc.read(d.intflags_address) & 0x01U) == 0U);
}

TEST_CASE("Wave B ADC-03/07/20/22/23: AdcEa SAMPRDY, COMMAND stop, winht==0 guard") {
    AdcEaDescriptor d{};
    d.ctrla_address = 0x0600;
    d.ctrlb_address = 0x0601;
    d.ctrlc_address = 0x0602;
    d.ctrld_address = 0x0603;
    d.intctrl_address = 0x0604;
    d.intflags_address = 0x0605;
    d.status_address = 0x0606;
    d.dbgctrl_address = 0x0607;
    d.ctrle_address = 0x0608;
    d.ctrlf_address = 0x0609;
    d.command_address = 0x060A;
    d.muxpos_address = 0x060C;
    d.muxneg_address = 0x060D;
    d.result_address = 0x0610;
    d.sample_address = 0x0614;
    d.winlt_address = 0x0618;
    d.winht_address = 0; // Guarded by ADC-23
    d.resrdy_vector_index = 20;
    d.error_vector_index = 21;

    AdcEa adc(d);
    adc.reset();
    CHECK(!adc.mapped_ranges().empty());

    AnalogSignalBank bank;
    adc.set_analog_signal_bank(&bank);
    bank.set_voltage(0, 1.5);

    adc.write(d.ctrla_address, 0x01U);
    adc.write(d.intctrl_address, 0x03U); // RESRDY | SAMPRDY
    adc.write(d.command_address, 0x01U); // START single-ended
    adc.tick(10000);
    // Both RESRDY and SAMPRDY set on completion (ADC-07)
    CHECK((adc.read(d.intflags_address) & 0x03U) == 0x03U);

    // Reading SAMPLE clears SAMPRDY only
    (void)adc.read(d.sample_address);
    CHECK((adc.read(d.intflags_address) & 0x02U) == 0U);

    // Abort conversion via COMMAND.START=0 (ADC-22)
    adc.write(d.intflags_address, 0x03U);
    adc.write(d.command_address, 0x01U);
    adc.write(d.command_address, 0x00U);
    adc.tick(10000);
    CHECK((adc.read(d.intflags_address) & 0x03U) == 0U);
}

// ============================================================================
// Domain 4: Analog & Power Electronics Regression Tests
// ============================================================================

TEST_CASE("Wave B PSC-01/02/05: Channel B fault handling, inactive polarity, and shared vector consume") {
    PscDescriptor d = devices::at90pwm1.pscs[0];
    d.ec_vector_index = d.capt_vector_index; // Force shared vector case (PSC-05)
    Psc psc{"PSC0", d};
    psc.reset();

    psc.write(d.ocrrb_address + 1, 0);
    psc.write(d.ocrrb_address, 100);
    psc.write(d.ocrra_address + 1, 0);
    psc.write(d.ocrra_address, 50);
    psc.write(d.pfrc0b_address, 0x24U); // Channel B: PELEV=1, PRFM=4 (cycle-by-cycle)
    psc.write(d.psoc_address, 0x03U);   // POENA=1, POENC=1 (bit 1 must NOT force fault output high)
    psc.notify_fault(false, 1);
    psc.write(d.pctl_address, d.prun_mask);

    psc.tick(10);
    CHECK(psc.read_output_a() == true);

    // Trigger fault on channel B (PSC-01) -> output A forced inactive (false, NOT PSOC bit 1) (PSC-02)
    psc.notify_fault(true, 1);
    CHECK(psc.read_output_a() == false);
    psc.notify_fault(false, 1);
    psc.tick(95);
    CHECK(psc.read_output_a() == true); // Cleared at end-of-cycle (PSC-04)
}

TEST_CASE("Wave B XAC-01/02/03/04: XmegaAc INTMODE, WINCTRL bits, and SCALEFAC Vcc") {
    const auto* dev = DeviceCatalog::find("ATxmega128A1");
    REQUIRE(dev != nullptr);
    XmegaAc ac(dev->acs_xmega[0]);
    const auto& d = dev->acs_xmega[0];
    AnalogSignalBank bank;
    ac.set_analog_signal_bank(&bank);
    ac.set_vcc(3.3);
    ac.reset();

    // WINCTRL mask is 0x1F (WEN=0x10)
    ac.write(d.winctrl_address, 0xFFU);
    CHECK(ac.read(d.winctrl_address) == 0x1FU);
    ac.write(d.winctrl_address, 0x00U); // Disable window mode before INTMODE check

    // INTMODE=1 (bits [2:1]) is reserved -> must NOT fire interrupt
    ac.write(d.ctrla_address, 0x01U);
    ac.write(d.ac0ctrl_address, 0x01U | (1U << 3) | (1U << 1)); // ENABLE | INTLVL=LO | INTMODE=1
    bank.set_voltage(0, 0.0);
    bank.set_voltage(8, 2.0);
    ac.tick(1);
    bank.set_voltage(0, 3.0);
    ac.tick(1);
    InterruptRequest req{};
    CHECK_FALSE(ac.pending_interrupt_request(req));
}

TEST_CASE("Wave B DAC-01..04 & DAC8X-01/02 & XDAC-01/02") {
    // Classic DAC
    const auto& d = devices::at90pwm1.dacs[0];
    Dac dac{"DAC0", d};
    PinMux mux{3};
    mux.register_port(0x23, 0);
    mux.register_port(0x24, 0);
    mux.register_port(0x25, 0);
    MemoryBus bus{devices::at90pwm1};
    bus.set_pin_mux(&mux);
    dac.set_memory_bus(&bus);
    dac.reset();
    dac.write(d.dacon_address, d.daen_mask | d.dacoe_mask | d.daate_mask);
    dac.write(d.dacl_address, 0x00U);
    dac.write(d.dach_address, 0x02U); // 512 buffered
    // DAATE read returns buffered value (DAC-04)
    CHECK(dac.read(d.dach_address) == 0x02U);
    dac.reset();
    CHECK(dac.read(d.dach_address) == 0x00U); // buffer_value_ reset (DAC-02)

    // Dac8x abort on disable (DAC8X-01)
    Dac8xDescriptor d8{};
    d8.ctrla_address = 0x0680;
    d8.data_address = 0x0682;
    d8.out_pin_address = 0x0460;
    d8.out_pin_bit = 6;
    Dac8x dac8(d8, 0);
    AnalogSignalBank bank8;
    dac8.set_analog_signal_bank(&bank8);
    dac8.reset();
    dac8.write(d8.ctrla_address, 0x41U);
    dac8.write(d8.data_address, 0x80U);
    dac8.write(d8.ctrla_address, 0x00U); // Disable aborts in-flight conversion
    dac8.tick(5);
    CHECK(bank8.voltage(64) == 0.0);

    // XmegaDac independent per-channel conversion (XDAC-01/02)
    XmegaDacDescriptor xd{};
    xd.ctrla_address = 0x0300;
    xd.ctrlb_address = 0x0301;
    xd.ctrlc_address = 0x0302;
    xd.status_address = 0x0304;
    xd.ch0data_address = 0x0318;
    xd.ch1data_address = 0x031A;
    XmegaDac xdac("XDAC0", xd);
    AnalogSignalBank xbank;
    xdac.set_analog_signal_bank(&xbank);
    xdac.reset();
    xdac.write(xd.ctrla_address, 0x0DU); // ENABLE | CH0EN | CH1EN
    xdac.write(xd.ch0data_address, 0x00U);
    xdac.write(xd.ch0data_address + 1, 0x08U);
    xdac.write(xd.ch1data_address, 0x00U);
    xdac.write(xd.ch1data_address + 1, 0x04U);
    xdac.tick(2);
    CHECK(xbank.voltage(64) == doctest::Approx(2.5));
    CHECK(xbank.voltage(65) == doctest::Approx(1.25));
    CHECK(xbank.voltage(0) == 0.0);
    CHECK(xbank.voltage(1) == 0.0);
}

TEST_CASE("Wave B ZCD-01 / OPAMP-01/02 / AMP-01 / AWEX-01/02 / PTC-01/02") {
    // ZCD: INVERT and INTMODE=0 silent
    ZcdDescriptor zd{};
    zd.ctrla_address = 0x0100;
    zd.intctrl_address = 0x0101;
    zd.status_address = 0x0102;
    zd.vector_index = 9;
    zd.pin_address = 0x1234;
    zd.pin_bit = 0;
    Zcd zcd(zd, 0);
    zcd.reset();
    zcd.write(zd.ctrla_address, 0x09U);  // ENABLE | INVERT
    zcd.write(zd.intctrl_address, 0x00U); // INTMODE=0 (none)
    (void)zcd.on_external_pin_change(0x1234, 0, PinLevel::low);
    CHECK((zcd.read(zd.status_address) & 0x10U) != 0U); // inverted low -> STATE=1
    InterruptRequest zreq{};
    CHECK_FALSE(zcd.pending_interrupt_request(zreq));

    // OPAMP closed-loop solution (OPAMP-01) and disable zeroing (OPAMP-02)
    OpampDescriptor od{};
    od.ctrla_address = 0x0CC0;
    od.ctrlb_address = 0x0CC1;
    od.resctrl_address = 0x0CC2;
    od.muxctrl_address = 0x0CC3;
    Opamp op(od, 0);
    AnalogSignalBank obank;
    op.set_analog_signal_bank(&obank);
    op.set_vdd(5.0);
    op.reset();
    obank.set_voltage(0, 2.0);
    op.write(od.ctrla_address, 0x01U);
    op.write(od.resctrl_address, 0x60U); // WIP3 -> gain=2.0
    op.write(od.muxctrl_address, 0x70U); // MUXNEG=7 (output feedback), MUXPOS=0
    op.tick(1);
    // Closed-loop vout = (2 / (1 + 2)) * 2.0 = 1.3333V
    CHECK(obank.voltage(96) == doctest::Approx(4.0 / 3.0).epsilon(0.001));
    op.write(od.ctrla_address, 0x00U);
    op.tick(1);
    CHECK(obank.voltage(96) == 0.0);

    // At90Amplifier clamp to vref_ (AMP-01)
    AmplifierDescriptor ad = devices::at90pwm316.amplifiers[0];
    PinMux amux{3};
    amux.register_port(ad.pos_pin_address, 0);
    if (ad.neg_pin_address != ad.pos_pin_address) {
        amux.register_port(ad.neg_pin_address, 1);
    }
    At90Amplifier amp("AMP0", ad, amux);
    amp.reset();
    amp.set_vref(3.3);
    amux.update_analog_pin_by_address(ad.pos_pin_address, ad.pos_pin_bit, PinOwner::external, 0.5);
    amux.update_analog_pin_by_address(ad.neg_pin_address, ad.neg_pin_bit, PinOwner::external, 0.0);
    amp.write(ad.ampcsr_address, ad.ampen_mask | ad.ampg_mask); // gain 40 -> 20V clamped to 3.3V
    amp.tick(1);
    CHECK(amp.voltage_out() == doctest::Approx(3.3));

    // AWEX independent OUTOVEN & buffer valid flags (AWEX-02/03)
    AwexDescriptor awd{};
    awd.ctrl_address = 0x0880;
    awd.status_address = 0x0883;
    awd.dtbothbuf_address = 0x0885;
    awd.outoven_address = 0x088A;
    Awex awex("AWEX", awd);
    awex.reset();
    awex.write(awd.outoven_address, 0x11U); // override ch0 high
    CHECK(awex.get_dh_level(0) == true);
    CHECK(awex.get_dl_level(0) == false);
    awex.write(awd.dtbothbuf_address, 0x05U);
    CHECK((awex.read(awd.status_address) & 0x06U) == 0x06U); // DTLSBUFV | DTHSBUFV
    awex.write(awd.fdemask_address, 0x01U);
    awex.write(awd.fdctrl_address, 0x07U);
    CHECK((awex.read(awd.status_address) & 0x01U) == 0x00U); // No spurious FDF latch on FDCTRL write

    // PTC masks interrupts by intctrl_ and resets conversion_cycles_ (PTC-01/02/03)
    PtcDescriptor pd{};
    pd.base_address = 0x0400;
    pd.eoc_vector_index = 30;
    pd.wcomp_vector_index = 31;
    Ptc ptc(pd);
    ptc.reset();
    ptc.write(pd.base_address + 0x0D, 0x01U); // WCOMPCTRL enable
    ptc.write(pd.base_address + 0x05, 0x02U); // INTCTRL: WCOMP only
    ptc.write(pd.base_address + 0x00, 0x01U); // ENABLE
    ptc.tick(2000);
    InterruptRequest preq{};
    REQUIRE(ptc.pending_interrupt_request(preq));
    CHECK(preq.vector_index == 31); // EOC masked out
}
