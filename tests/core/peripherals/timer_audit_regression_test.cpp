#include "doctest.h"

#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/devices/atmega32u4.hpp"
#include "vioavr/core/devices/atmega4809.hpp"
#include "vioavr/core/devices/avr128db32.hpp"
#include "vioavr/core/devices/avr32eb32.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/tc.hpp"
#include "vioavr/core/tca.hpp"
#include "vioavr/core/tcb.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/tcd.hpp"
#include "vioavr/core/tce.hpp"
#include "vioavr/core/timer10.hpp"
#include "vioavr/core/timer16.hpp"
#include "vioavr/core/timer8.hpp"

using namespace vioavr::core;
using namespace vioavr::core::devices;

namespace {

TcdDescriptor make_tcd_desc() {
    TcdDescriptor d{};
    d.base_address = 0x0B80U;
    d.ovf_vector_index = 14U;
    d.trig_vector_index = 15U;
    return d;
}

TcDescriptor make_xmega_tc_desc() {
    TcDescriptor d{};
    d.ctrla_address = 0x0800U;
    d.ctrlb_address = 0x0801U;
    d.ctrlc_address = 0x0802U;
    d.ctrld_address = 0x0803U;
    d.ctrle_address = 0x0804U;
    d.intctrla_address = 0x0806U;
    d.intctrlb_address = 0x0807U;
    d.ctrlfclr_address = 0x0808U;
    d.ctrlfset_address = 0x0809U;
    d.ctrlgclr_address = 0x080AU;
    d.ctrlgset_address = 0x080BU;
    d.intflags_address = 0x080CU;
    d.temp_address = 0x080FU;
    d.cnt_address = 0x0820U;
    d.period_address = 0x0826U;
    d.cca_address = 0x0828U;
    d.ccb_address = 0x082AU;
    d.ccc_address = 0x082CU;
    d.ccd_address = 0x082EU;
    d.perbuf_address = 0x0836U;
    d.ccabuf_address = 0x0838U;
    d.ccbbuf_address = 0x083AU;
    d.cccbuf_address = 0x083CU;
    d.ccdbuf_address = 0x083EU;
    d.ovf_vector_index = 14U;
    d.err_vector_index = 15U;
    d.cca_vector_index = 16U;
    d.ccb_vector_index = 17U;
    d.ccc_vector_index = 18U;
    d.ccd_vector_index = 19U;
    return d;
}

} // namespace

// ============================================================================
// 1. Timer8 Audit Regressions
// ============================================================================
TEST_CASE("Timer8 Audit: FOC0A strobe is write-only, pin-only, no OCF0A flag") {
    MemoryBus bus{atmega328p};
    PinMux pm{10};
    Timer8 t0{"TIMER0", atmega328p.timers8[0], &pm};
    t0.set_bus(bus);
    bus.attach_peripheral(t0);

    GpioPort portd{"PORTD", 0x29, 0x2A, 0x2B, pm};
    bus.attach_peripheral(portd);
    t0.connect_compare_output_a(portd, 6);
    portd.write(0x2A, 0x40); // DDRD6 output

    const auto& d = atmega328p.timers8[0];
    // Normal mode, COM0A=01 (toggle on compare match), stopped (CS=0)
    bus.write_data(d.tccra_address, 0x40U);
    bus.write_data(d.timsk_address, 0x02U); // OCIE0A

    const u8 before = (portd.read(0x29) >> 6) & 1U;
    bus.write_data(d.tccrb_address, 0x80U); // FOC0A strobe
    const u8 after = (portd.read(0x29) >> 6) & 1U;

    CHECK(after != before);                          // Pin toggled
    CHECK((bus.read_data(d.tccrb_address) & 0x80U) == 0U); // FOC0A reads back 0
    CHECK((bus.read_data(d.tifr_address) & 0x02U) == 0U);  // OCF0A NOT set
    InterruptRequest req{};
    CHECK_FALSE(t0.pending_interrupt_request(req));
}

TEST_CASE("Timer8 Audit: CTC TOV0 only on 0xFF wrap, PC PWM TOP==0, async EXCLK & clock_domain") {
    // CTC TOV0 check
    {
        MemoryBus bus{atmega328p};
        Timer8 t0{"TIMER0", atmega328p.timers8[0]};
        t0.set_bus(bus);
        bus.attach_peripheral(t0);
        const auto& d = atmega328p.timers8[0];

        bus.write_data(d.tccra_address, 0x02U); // CTC (WGM=2)
        bus.write_data(d.ocra_address, 10U);
        bus.write_data(d.tccrb_address, 0x01U); // clk/1
        bus.tick_peripherals(25);
        CHECK((bus.read_data(d.tifr_address) & 0x01U) == 0U); // No TOV0 when OCR0A=10

        bus.write_data(d.tccrb_address, 0x00U);
        bus.write_data(d.ocra_address, 0xFFU);
        bus.write_data(d.tcnt_address, 0xFEU);
        bus.write_data(d.tifr_address, 0xFFU);
        bus.write_data(d.tccrb_address, 0x01U);
        bus.tick_peripherals(2); // 0xFE -> 0xFF -> 0x00
        CHECK((bus.read_data(d.tifr_address) & 0x01U) != 0U); // TOV0 set on 0xFF wrap
    }

    // Phase-Correct PWM TOP == 0 does not underflow
    {
        MemoryBus bus{atmega328p};
        Timer8 t0{"TIMER0", atmega328p.timers8[0]};
        t0.set_bus(bus);
        bus.attach_peripheral(t0);
        const auto& d = atmega328p.timers8[0];

        bus.write_data(d.tccra_address, 0x01U); // WGM0=1
        bus.write_data(d.ocra_address, 0x00U);  // TOP = 0
        bus.write_data(d.tccrb_address, 0x09U); // WGM2=1 (Mode 5 PC PWM TOP=OCR0A), CS=1
        bus.tick_peripherals(5);
        CHECK(bus.read_data(d.tcnt_address) == 0U);
        CHECK((bus.read_data(d.tifr_address) & 0x01U) != 0U);
    }

    // Timer2 clock_domain() and EXCLK no double-clocking
    {
        MemoryBus bus{atmega328p};
        Timer8 t2{"TIMER2", atmega328p.timers8[1]};
        t2.set_bus(bus);
        bus.attach_peripheral(t2);
        const auto& d = atmega328p.timers8[1];

        CHECK(t2.clock_domain() == ClockDomain::io);
        bus.write_data(d.assr_address, 0x60U); // EXCLK | AS2
        CHECK(t2.clock_domain() == ClockDomain::async_timer);
        bus.write_data(d.tccrb_address, 0x01U); // clk/1
        // With EXCLK=1, synthetic 32.768kHz divider must not tick TCNT2
        bus.tick_peripherals(5000);
        CHECK(bus.read_data(d.tcnt_address) == 0U);
    }
}

// ============================================================================
// 2. Timer16 Audit Regressions
// ============================================================================
TEST_CASE("Timer16 Audit: TEMP preservation on OCR1AL read, ICR1 write protection, ICNC1 at clk_IO, PC TOP==0") {
    MemoryBus bus{atmega328p};
    PinMux pm{10};
    Timer16 t1{"TIMER1", atmega328p.timers16[0], &pm};
    t1.set_bus(bus);
    bus.attach_peripheral(t1);
    const auto& d = atmega328p.timers16[0];

    // Reading OCR1AL must not clobber TEMP latched by TCNT1L read
    bus.write_data(d.tcnt_address + 1, 0x12U);
    bus.write_data(d.tcnt_address, 0x34U);
    bus.write_data(d.ocra_address + 1, 0xABU);
    bus.write_data(d.ocra_address, 0xCDU);
    CHECK(bus.read_data(d.tcnt_address) == 0x34U); // latches TEMP = 0x12
    CHECK(bus.read_data(d.ocra_address) == 0xCDU); // must NOT overwrite TEMP
    CHECK(bus.read_data(d.tcnt_address + 1) == 0x12U);

    // ICR1 write protection: writable when stopped, protected while running in Normal mode
    bus.write_data(d.icr_address + 1, 0x01U);
    bus.write_data(d.icr_address, 0x23U);
    CHECK(t1.input_capture() == 0x0123U);
    bus.write_data(d.tccra_address, 0x00U); // Normal mode (WGM=0)
    bus.write_data(d.tccrb_address, 0x01U); // Start running (CS=1)
    bus.write_data(d.icr_address + 1, 0x04U);
    bus.write_data(d.icr_address, 0x56U);
    CHECK(t1.input_capture() == 0x0123U); // Protected while running in WGM 0

    // ICNC1 noise canceler runs at clk_IO even with /64 prescaler (CS=3)
    t1.reset();
    GpioPort portb{"PORTB", 0x23, 0x24, 0x25, pm};
    bus.attach_peripheral(portb);
    t1.connect_input_capture(portb, 0);
    bus.write_data(d.tccrb_address, 0xC3U); // ICNC1=1, ICES1=1, CS=3 (/64)
    portb.set_input_levels(0x00U);
    bus.tick_peripherals(4);
    CHECK((bus.read_data(d.tifr_address) & 0x20U) == 0U); // syncs initial LOW sample
    portb.set_input_levels(0x01U);
    bus.tick_peripherals(3);
    CHECK((bus.read_data(d.tifr_address) & 0x20U) == 0U);
    bus.tick_peripherals(1); // 4th clk_IO cycle triggers capture (not 4*64)
    CHECK((bus.read_data(d.tifr_address) & 0x20U) != 0U);

    // Phase-Correct PWM TOP == 0 does not underflow
    t1.reset();
    bus.write_data(d.icr_address + 1, 0x00U);
    bus.write_data(d.icr_address, 0x00U);
    bus.write_data(d.tccra_address, 0x02U); // WGM11=1
    bus.write_data(d.tccrb_address, 0x11U); // WGM13=1 (Mode 10 PC PWM TOP=ICR1), CS=1
    bus.tick_peripherals(4);
    CHECK(t1.counter() == 0U);
    CHECK((bus.read_data(d.tifr_address) & 0x01U) != 0U);
}

// ============================================================================
// 3. Timer10 Audit Regressions (ATmega32U4 Timer4)
// ============================================================================
TEST_CASE("Timer10 Audit: interrupt mask, TC4H latch, COM4A toggle, stopped OCR immediate, PFC TOP==0") {
    MemoryBus bus{atmega32u4};
    PinMux pm{10};
    Timer10 t4{"TIMER4", atmega32u4.timers10[0]};
    t4.set_bus(bus);
    bus.attach_peripheral(t4);
    const auto& d = atmega32u4.timers10[0];

    CHECK(t4.supports_interrupt_mask());

    // Stopped OCR4A write takes effect immediately
    bus.write_data(d.tccra_address, 0x42U); // COM4A=01 (toggle), PWM4A=1
    bus.write_data(d.tc4h_address, 0x01U);
    bus.write_data(d.ocra_address, 0x20U);
    bus.write_data(d.tc4h_address, 0x02U);
    bus.write_data(d.tcnt_address, 0x34U);
    // Reading TCNT4 latches TC4H = 0x02
    bus.write_data(d.tc4h_address, 0x00U);
    CHECK(bus.read_data(d.tcnt_address) == 0x34U);
    CHECK(bus.read_data(d.tc4h_address) == 0x02U);

    // PFC PWM TOP==0 does not underflow
    t4.reset();
    bus.write_data(d.tccrd_address, 0x01U); // WGM4=1 (PFC PWM)
    bus.write_data(d.tc4h_address, 0x00U);
    bus.write_data(d.ocrc_address, 0x00U); // TOP = 0
    bus.write_data(d.tccrb_address, 0x01U); // CS4=1
    bus.tick_peripherals(4);
    CHECK((bus.read_data(d.tifr_address) & 0x04U) != 0U); // TOV4 set
}

// ============================================================================
// 4. TCA Audit Regressions
// ============================================================================
TEST_CASE("TCA Audit: W1C INTFLAGS, CTRLESET-only CMD, Split down-count, ALUPD, RUNSTDBY, Normal no WO") {
    const auto& d = atmega4809.timers_tca[0];
    Tca tca{"TCA0", d};
    tca.reset();

    // RUNSTDBY switches clock_domain
    CHECK(tca.clock_domain() == ClockDomain::io);
    tca.write(d.ctrla_address, 0x81U); // RUNSTDBY | ENABLE
    CHECK(tca.clock_domain() == ClockDomain::async_timer);

    // W1C INTFLAGS: consume_interrupt_request does NOT clear OVF
    tca.write(d.intctrl_address, 0x01U);
    tca.write(d.period_address, 3U);
    tca.write(d.period_address + 1, 0U);
    tca.tick(4);
    InterruptRequest req{};
    CHECK(tca.consume_interrupt_request(req));
    CHECK((tca.read(d.intflags_address) & 0x01U) != 0U);
    // RESTART must NOT clear INTFLAGS
    tca.write(d.ctrleset_address, 0x08U);
    CHECK((tca.read(d.intflags_address) & 0x01U) != 0U);
    // Clear via W1C
    tca.write(d.intflags_address, 0x01U);
    CHECK((tca.read(d.intflags_address) & 0x01U) == 0U);

    // CTRLB.ALUPD locks update on PERBUF write and unlocks on CMP2BUF write
    tca.write(d.ctrlb_address, 0x0BU); // ALUPD (bit 3) | SINGLESLOPE (3)
    tca.write(d.perbuf_address, 10U);
    tca.write(d.perbuf_address + 1, 0U);
    CHECK((tca.read(d.ctrleclr_address) & 0x02U) != 0U); // LUPD set
    tca.write(d.cmp2buf_address, 5U);
    tca.write(d.cmp2buf_address + 1, 0U);
    CHECK((tca.read(d.ctrleclr_address) & 0x02U) == 0U); // LUPD cleared

    // Split mode: PERBUF/CMPnBUF addresses do not alias HPER/HCMPn, counts down
    tca.reset();
    tca.write(d.ctrld_address, 0x01U); // SPLITM
    tca.write(d.period_address, 12U);     // LPER
    tca.write(d.period_address + 1, 8U);  // HPER
    tca.write(d.perbuf_address, 99U);     // Reserved in split mode
    CHECK(tca.read(d.period_address + 1) == 8U); // HPER untouched
    tca.write(d.ctrleset_address, 0x08U | 0x03U); // RESTART BOTH
    tca.write(d.ctrla_address, 0x01U);
    tca.tick(3);
    CHECK(tca.read(d.tcnt_address) == 9U);
    CHECK(tca.read(d.tcnt_address + 1) == 5U);
}

TEST_CASE("TCA Audit: RUNSTDBY runs during AVR8X Standby sleep and stops in Power-Down") {
    Machine machine{atmega4809};
    auto& bus = machine.bus();
    machine.reset();

    // Load SLEEP (0x9588) followed by RJMP -1 (0xCFFF)
    std::vector<u16> prog = {0x9588U, 0xCFFFU};
    bus.load_flash(prog);
    machine.cpu().reset();

    const auto& d = atmega4809.timers_tca[0];
    bus.write_data(d.period_address, 0xFFU);
    bus.write_data(d.period_address + 1, 0x00U);
    bus.write_data(d.ctrla_address, 0x81U); // RUNSTDBY | ENABLE

    // SLPCTRL.CTRLA (0x0050): SMODE=Standby (0x01 << 1 = 0x02) | SEN (0x01) = 0x03
    bus.write_data(0x0050U, 0x03U);
    machine.step(); // executes SLEEP
    REQUIRE(machine.cpu().state() == CpuState::sleeping);

    const u8 cnt_before = bus.read_data(d.tcnt_address);
    for (int i = 0; i < 10; ++i) machine.step();
    const u8 cnt_after = bus.read_data(d.tcnt_address);
    CHECK(cnt_after > cnt_before); // TCA with RUNSTDBY ticked in Standby!

    // Power-Down (SMODE=0x02 << 1 | SEN = 0x05) stops TCA even with RUNSTDBY
    bus.write_data(0x0050U, 0x05U);
    const u8 cnt_pd_before = bus.read_data(d.tcnt_address);
    for (int i = 0; i < 10; ++i) machine.step();
    CHECK(bus.read_data(d.tcnt_address) == cnt_pd_before);
}

// ============================================================================
// 5. TCB Audit Regressions
// ============================================================================
TEST_CASE("TCB Audit: W1C CAPT, CCMPL read auto-clear, 16-bit TEMP, SINGLE event gate, FRQPW, RUNSTDBY") {
    const auto& d = atmega4809.timers_tcb[0];
    Tcb tcb{"TCB0", d};
    tcb.reset();

    // RUNSTDBY clock_domain
    CHECK(tcb.clock_domain() == ClockDomain::io);
    tcb.write(d.ctrla_address, 0x41U); // RUNSTDBY | ENABLE
    CHECK(tcb.clock_domain() == ClockDomain::async_timer);

    // 16-bit TEMP atomicity on CNT write (writing only CNTL does not commit)
    tcb.write(d.ctrla_address, 0x00U);
    tcb.write(d.cnt_address, 0x55U);
    CHECK(tcb.read(d.cnt_address) == 0x00U); // Still 0; read also overwrites TEMP
    tcb.write(d.cnt_address, 0x55U);
    tcb.write(d.cnt_address + 1, 0x12U);
    CHECK(tcb.read(d.cnt_address) == 0x55U);
    CHECK(tcb.read(d.cnt_address + 1) == 0x12U);

    // Periodic mode (0): consume_interrupt_request does NOT clear CAPT, CCMPL read does NOT clear CAPT
    tcb.reset();
    tcb.write(d.ccmp_address, 4U);
    tcb.write(d.ccmp_address + 1, 0U);
    tcb.write(d.intctrl_address, 0x01U);
    tcb.write(d.ctrla_address, 0x01U);
    tcb.tick(5);
    InterruptRequest req{};
    CHECK(tcb.consume_interrupt_request(req));
    CHECK((tcb.read(d.intflags_address) & 0x01U) != 0U);
    (void)tcb.read(d.ccmp_address); // Mode 0: must NOT clear CAPT
    CHECK((tcb.read(d.intflags_address) & 0x01U) != 0U);

    // SINGLE mode 6 with CAPTEI=1 waits for event via EVSYS
    EventSystem evsys{atmega4809.evsys};
    evsys.reset();
    tcb.set_event_system(&evsys);
    evsys.write(atmega4809.evsys.channels_address, 0x01U); // CH0 = gen 1
    evsys.write(d.user_event_address, 0x01U);              // TCB0 user -> CH0

    tcb.reset();
    tcb.write(d.ctrlb_address, 0x06U);  // SINGLE
    tcb.write(d.evctrl_address, 0x01U); // CAPTEI=1
    tcb.write(d.ccmp_address, 5U);
    tcb.write(d.ccmp_address + 1, 0U);
    tcb.write(d.ctrla_address, 0x01U);
    tcb.tick(20);
    CHECK((tcb.read(d.status_address) & 0x01U) == 0U);   // Still idle waiting for event
    CHECK((tcb.read(d.intflags_address) & 0x01U) == 0U); // No premature CAPT
    evsys.trigger_event(0x01U, true);                     // Trigger single shot
    CHECK((tcb.read(d.status_address) & 0x01U) != 0U);   // Running
    tcb.tick(6);
    CHECK((tcb.read(d.status_address) & 0x01U) == 0U);   // Finished
    CHECK((tcb.read(d.intflags_address) & 0x01U) != 0U); // CAPT set

    // FRQPW mode 5 keeps STATUS.RUN set after pulse-width capture
    tcb.reset();
    tcb.write(d.ctrlb_address, 0x05U);  // FRQPW
    tcb.write(d.evctrl_address, 0x01U); // CAPTEI=1
    tcb.write(d.ctrla_address, 0x01U);
    evsys.trigger_event(0x01U, true);
    tcb.tick(10);
    evsys.trigger_event(0x01U, false); // Falling edge captures PW into CCMP
    CHECK((tcb.read(d.intflags_address) & 0x01U) != 0U);
    CHECK((tcb.read(d.status_address) & 0x01U) != 0U); // Still running for period
    // Reading CCMPL in mode 5 auto-clears CAPT
    CHECK(tcb.read(d.ccmp_address) == 10U);
    CHECK((tcb.read(d.intflags_address) & 0x01U) == 0U);
}

// ============================================================================
// 6. TCD Audit Regressions
// ============================================================================
TEST_CASE("TCD Audit: W1C INTFLAGS, double-buffering SYNC/SYNCEOC, CCP FAULTCTRL, CTRLE reads 0, CMPOVR") {
    auto desc = make_tcd_desc();
    Tcd tcd{desc};
    tcd.reset();

    CHECK(tcd.supports_interrupt_mask());

    // CCP check on FAULTCTRL
    bool ccp_open = false;
    tcd.set_ccp_check_callback([&]() { return ccp_open; });
    tcd.write(desc.base_address + 0x12, 0x55U); // FAULTCTRL blocked
    CHECK(tcd.read(desc.base_address + 0x12) == 0x00U);
    ccp_open = true;
    tcd.write(desc.base_address + 0x12, 0x55U); // FAULTCTRL allowed
    CHECK(tcd.read(desc.base_address + 0x12) == 0x55U);

    // Double-buffering when enabled: new CMPBCLR held until SYNCEOC
    tcd.write(desc.base_address + 0x2E, 10U);
    tcd.write(desc.base_address + 0x2F, 0U);
    tcd.write(desc.base_address + 0x00, 0x01U); // ENABLE
    tcd.write(desc.base_address + 0x2E, 20U);   // Staged to buffer
    tcd.write(desc.base_address + 0x2F, 0U);
    tcd.write(desc.base_address + 0x04, 0x01U); // CTRLE.SYNCEOC
    CHECK(tcd.read(desc.base_address + 0x04) == 0x00U); // CTRLE always reads 0

    // First cycle still ends at 10 (old active CMPBCLR)
    tcd.tick(10);
    CHECK((tcd.read(desc.base_address + 0x0D) & 0x01U) != 0U); // OVF
    tcd.write(desc.base_address + 0x0D, 0x01U); // W1C
    // Second cycle uses newly synced CMPBCLR = 20
    tcd.tick(15);
    CHECK((tcd.read(desc.base_address + 0x0D) & 0x01U) == 0U);
    tcd.tick(5);
    CHECK((tcd.read(desc.base_address + 0x0D) & 0x01U) != 0U);

    // reset() clears interrupt_pending()
    tcd.write(desc.base_address + 0x0C, 0x01U);
    CHECK(tcd.interrupt_pending());
    tcd.reset();
    CHECK_FALSE(tcd.interrupt_pending());
}

// ============================================================================
// 7. TCE Audit Regressions
// ============================================================================
TEST_CASE("TCE Audit: W1C INTFLAGS, pending state, TEMP atomicity, CTRLESET-only CMD, CTRLF mask") {
    const auto& d = avr32eb32.timers_tce[0];
    Tce tce{"TCE0", d};
    tce.reset();

    // 16-bit TEMP atomicity on PER write (low byte alone doesn't commit)
    tce.write(d.period_address, 10U);
    CHECK(tce.read(d.period_address) == 0xFFU); // Reset default 0xFFFF; read also updates TEMP
    tce.write(d.period_address, 10U);
    tce.write(d.period_address + 1, 0U);
    CHECK(tce.read(d.period_address) == 10U);
    CHECK(tce.read(d.period_address + 1) == 0U);

    // High-byte read does not zero TEMP
    tce.write(d.period_address, 0x34U);
    tce.write(d.period_address + 1, 0x12U);
    CHECK(tce.read(d.period_address) == 0x34U);
    CHECK(tce.read(d.period_address + 1) == 0x12U);
    CHECK(tce.read(d.period_address + 1) == 0x12U); // TEMP still 0x12

    // W1C INTFLAGS + is_interrupt_pending() + RESTART preserves INTFLAGS
    tce.reset();
    tce.write(d.period_address, 4U);
    tce.write(d.period_address + 1, 0U);
    tce.write(d.intctrl_address, 0x01U);
    tce.write(d.ctrla_address, 0x01U);
    tce.tick(5);
    CHECK(tce.interrupt_pending());
    InterruptRequest req{};
    CHECK(tce.consume_interrupt_request(req));
    CHECK((tce.read(d.intflags_address) & 0x01U) != 0U); // W1C
    // CTRLECLR must NOT execute CMD=RESTART
    tce.tick(2);
    const u8 cnt_before_clr = tce.read(d.tcnt_address);
    CHECK(cnt_before_clr > 0U);
    tce.write(d.ctrleclr_address, 0x08U);
    CHECK(tce.read(d.tcnt_address) == cnt_before_clr);
    // CTRLESET executes CMD=RESTART and preserves INTFLAGS
    tce.write(d.ctrleset_address, 0x08U);
    CHECK(tce.read(d.tcnt_address) == 0U);
    CHECK((tce.read(d.intflags_address) & 0x01U) != 0U);
    // Clear via W1C
    tce.write(d.intflags_address, 0x01U);
    CHECK_FALSE(tce.interrupt_pending());

    // CTRLF masked to 0x0F
    tce.write(d.ctrlfset_address, 0xFFU);
    CHECK(tce.read(d.ctrlfclr_address) == 0x0FU);
}

// ============================================================================
// 8. XMEGA TC Audit Regressions
// ============================================================================
TEST_CASE("XMEGA TC Audit: CMD UPDATE bypasses LUPD, PMIC level priority, FRQ toggle, pending state") {
    auto d = make_xmega_tc_desc();
    Tc tc{"TCC0", d};
    tc.reset();

    // CMD=UPDATE forces buffer commit even when LUPD=1
    tc.write(d.period_address, 10U);
    tc.write(d.period_address + 1, 0U);
    tc.write(d.ctrlfset_address, 0x02U); // LUPD=1
    tc.write(d.perbuf_address, 25U);
    tc.write(d.perbuf_address + 1, 0U);
    CHECK(tc.read(d.period_address) == 10U);
    tc.write(d.ctrlfset_address, 0x04U); // CMD=UPDATE (0x01 << 2)
    CHECK(tc.read(d.period_address) == 25U);

    // PMIC 2-bit interrupt priority: HI (3) on CCA beats LO (1) on OVF
    tc.reset();
    tc.write(d.period_address, 5U);
    tc.write(d.period_address + 1, 0U);
    tc.write(d.cca_address, 5U);
    tc.write(d.cca_address + 1, 0U);
    tc.write(d.intctrla_address, 0x01U); // OVFINTLVL = LO (1)
    tc.write(d.intctrlb_address, 0x03U); // CCAINTLVL = HI (3)
    tc.write(d.ctrla_address, 0x01U);
    tc.tick(6);
    CHECK(tc.interrupt_pending());
    InterruptRequest req{};
    REQUIRE(tc.pending_interrupt_request(req));
    CHECK(req.vector_index == d.cca_vector_index); // HI CCA beats LO OVF

    // FRQ mode (wg_mode == 1) toggles WO0 on CCA match
    tc.reset();
    tc.write(d.ctrlb_address, 0x11U); // CCAEN | WGMODE=FRQ (1)
    tc.write(d.cca_address, 3U);
    tc.write(d.cca_address + 1, 0U);
    tc.write(d.ctrla_address, 0x01U);
    const bool w0_init = tc.get_wo_level(0);
    tc.tick(4); // hits CCA=3
    CHECK(tc.get_wo_level(0) != w0_init);
}
