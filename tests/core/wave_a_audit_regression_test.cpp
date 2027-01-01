#include "doctest.h"

#include "vioavr/c_api.h"
#include "vioavr/core/ccl.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/devices/atmega4809.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/ext_interrupt.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/mvio.hpp"
#include "vioavr/core/pin_change_interrupt.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/sync_engine.hpp"
#include "vioavr/core/viospice.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>

using namespace vioavr::core;

TEST_CASE("WaveA SPICE-01: step_duration guards non-finite, non-positive, and halted CPU") {
    VioSpice spice(devices::atmega328p);
    std::vector<u16> nops(64, 0x0000U);
    spice.bus().load_flash(nops);
    spice.reset();

    const u64 c0 = spice.cpu().cycles();
    spice.step_duration(std::numeric_limits<double>::quiet_NaN());
    spice.step_duration(std::numeric_limits<double>::infinity());
    spice.step_duration(0.0);
    spice.step_duration(-1e-3);
    CHECK(spice.cpu().cycles() == c0);

    spice.cpu().halt();
    spice.step_duration(1e-3);
    CHECK(spice.cpu().cycles() == c0);
}

TEST_CASE("WaveA SPICE-02: non-finite voltage and invalid operating voltage guards") {
    VioSpice spice(devices::atmega328p);
    spice.reset();
    spice.set_operating_voltage(0.0);
    spice.set_operating_voltage(-3.3);
    spice.set_operating_voltage(std::numeric_limits<double>::quiet_NaN());
    spice.set_external_voltage(0, std::numeric_limits<double>::quiet_NaN());
    spice.set_external_voltage(0, std::numeric_limits<double>::infinity());
    spice.set_external_voltage(0, 5.0);
    CHECK(spice.analog_signal_bank().voltage(0) == doctest::Approx(5.0));
}

TEST_CASE("WaveA SPICE-03/04: reset clears pending changes, snapshot validation, partial drain") {
    VioSpice spice(devices::atmega328p);
    std::vector<u16> nops(64, 0x0000U);
    spice.bus().load_flash(nops);
    spice.reset();

    // Generate multiple pin changes
    (void)spice.consume_pin_changes(); // drain any initial reset changes
    spice.bus().write_data(0x24U, 0xFFU); // DDRB = output
    spice.bus().write_data(0x25U, 0x0FU); // PORTB = 0x0F
    auto all_before = spice.consume_pin_changes(2);
    CHECK(all_before.size() == 2U);
    auto rest = spice.consume_pin_changes(100);
    CHECK(!rest.empty());

    // Snapshot preserves cycle_accumulator and cycles, and rejects wrong data_space_copy size
    auto snap = spice.save_snapshot();
    snap.cycle_accumulator = 0.75;
    snap.cycles = 4242U;
    spice.restore_snapshot(snap);
    auto snap2 = spice.save_snapshot();
    CHECK(snap2.cycle_accumulator == doctest::Approx(0.75));
    CHECK(snap2.cycles == 4242U);
    CHECK(spice.cpu().cycles() == 4242U);

    snap.data_space_copy.resize(snap.data_space_copy.size() - 1);
    snap.cycle_accumulator = 0.125;
    snap.cycles = 9999U;
    spice.restore_snapshot(snap);
    CHECK(spice.save_snapshot().cycle_accumulator == doctest::Approx(0.75));
    CHECK(spice.cpu().cycles() == 4242U);
}

TEST_CASE("WaveA SPICE-04/06: C API null/zero guards and state save/restore validation") {
    VioSpiceHandle h = vioavr_create("atmega328p");
    REQUIRE(h != nullptr);

    VioAvrPinChange ch {};
    CHECK(vioavr_consume_pin_changes(h, nullptr, 4) == 0);
    CHECK(vioavr_consume_pin_changes(h, &ch, 0) == 0);
    CHECK(vioavr_consume_pin_changes(h, &ch, -1) == 0);

    double out = 0.0;
    CHECK(vioavr_get_analog_outputs(h, nullptr, 1) == 0);
    CHECK(vioavr_get_analog_outputs(h, &out, 0) == 0);
    CHECK(vioavr_get_analog_outputs(h, &out, -1) == 0);

    VioAvrSnapshot snap {};
    CHECK(vioavr_save_state(h, &snap) == VIOAVR_OK);
    CHECK(vioavr_restore_state(h, &snap) == VIOAVR_OK);

    // Corrupt magic must fail cleanly
    if (snap.size >= 4) {
        snap.data[0] ^= 0xFFU;
        CHECK(vioavr_restore_state(h, &snap) != VIOAVR_OK);
    }
    vioavr_destroy(h);
}

TEST_CASE("WaveA MACH-04/05: Machine reset and clean destruction") {
    auto m = Machine::create_for_device("ATmega4809");
    REQUIRE(m != nullptr);
    m->reset();
    CHECK(m->cpu().program_counter() == 0U);
    CHECK(m->cpu().cycles() == 0U);
}

TEST_CASE("WaveA SHM-06: DefaultSyncEngine destructor unblocks waiting thread") {
    auto sync = create_fixed_quantum_sync_engine(10);
    SyncEngine* raw = sync.get();
    raw->on_reset();
    std::atomic<bool> done {false};
    std::thread t([raw, &done]() {
        raw->wait_until_resumed();
        done = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    CHECK_FALSE(done.load());
    sync.reset(); // Must notify and unblock waiter instead of deadlocking
    t.join();
    CHECK(done.load());
}

TEST_CASE("WaveA GPIO-01/04/05: INTFLAGS mapped, INVEN+ISC, DDR pending") {
    PinMux pm {6};
    const auto& d = devices::atmega4809.ports[0];
    GpioPort port {d, pm};
    MemoryBus bus {devices::atmega4809};
    bus.attach_peripheral(port);
    port.reset();

    // GPIO-01: intflags_address mapped and clearable via bus
    CHECK(d.intflags_address != 0U);
    bus.write_data(d.pin_ctrl_base + 0, 0x05U); // LEVEL sense on PA0
    CHECK((bus.read_data(d.intflags_address) & 0x01U) != 0U); // PA0 is low -> immediate flag

    // GPIO-04: INVEN applied before LEVEL ISC
    port.set_input_levels(0x01U); // PA0 high
    port.write(d.intflags_address, 0xFFU);
    port.write(d.pin_ctrl_base + 0, 0x85U); // INVEN | LEVEL -> effective low -> triggers flag
    CHECK((port.read(d.intflags_address) & 0x01U) != 0U);

    // GPIO-05: DDR change marks pending change when PORT bit is high
    port.write(d.port_address, 0x02U);
    PinStateChange ch {};
    while (port.consume_pin_change(ch)) {}
    port.write(d.ddr_address, 0x02U);
    CHECK(port.consume_pin_change(ch));
    CHECK(ch.bit_index == 1U);
    CHECK(ch.level);

    // DDR 0->1 with PORT=0 on a high external pin queues a falling pin-change event
    port.set_input_levels(0x04U); // PA2 high externally, PORT2=0, DDR2=0
    while (port.consume_pin_change(ch)) {}
    port.write(d.ddr_address, 0x06U); // set DDR2=1
    CHECK(port.consume_pin_change(ch));
    CHECK(ch.bit_index == 2U);
    CHECK_FALSE(ch.level);
}

TEST_CASE("WaveA PMUX-01/03/04: PortMux reset & PinMux wired-AND") {
    PinMux pm {6};
    // Undriven GPIO input claimant with level 0 must NOT pull wired-AND bus low
    pm.claim_pin(0, 2, PinOwner::gpio);
    pm.update_pin(0, 2, PinOwner::gpio, false, false, false, false);
    pm.claim_pin(0, 2, PinOwner::twi);
    pm.update_pin(0, 2, PinOwner::twi, true, true, false, true);
    CHECK(pm.get_state(0, 2).drive_level == true);

    // Active output driving low DOES pull wired-AND bus low
    pm.claim_pin(0, 2, PinOwner::uart);
    pm.update_pin(0, 2, PinOwner::uart, true, false, false, false);
    CHECK(pm.get_state(0, 2).drive_level == false);

    // PortMux reset clears masks safely
    PortMux mux(devices::atmega4809.portmux);
    mux.set_pin_mux(&pm);
    mux.drive_tca0_wo(0, true, true);
    mux.reset();
    CHECK(mux.read(devices::atmega4809.portmux.tcaroutea_address) == 0U);
}

TEST_CASE("WaveA EINT-01/02/03/06: low-level INT0 does not latch EIFR and clears on reset") {
    PinMux pm {4};
    const auto& d = devices::atmega328p.ext_interrupts[0];
    ExtInterrupt eint {"EXTINT0", d, pm, 0U};
    eint.reset();

    // Set INT0 to low-level (ISC01:0 = 00) and enable INT0 in EIMSK
    eint.write(d.eicra_address, 0x00U);
    eint.write(d.eimsk_address, 0x01U);
    CHECK(eint.on_external_pin_change(0x29U, 2, PinLevel::low));

    InterruptRequest req {};
    CHECK(eint.pending_interrupt_request(req));
    CHECK((eint.read(d.eifr_address) & 0x01U) == 0U); // Must NOT latch EIFR
    CHECK(eint.consume_interrupt_request(req));
    CHECK(eint.pending_interrupt_request(req)); // Re-fires while still low

    // Disable in EIMSK -> no longer consumable
    eint.write(d.eimsk_address, 0x00U);
    CHECK_FALSE(eint.consume_interrupt_request(req));

    // Re-enable -> immediately re-evaluates low level
    eint.write(d.eimsk_address, 0x01U);
    CHECK(eint.pending_interrupt_request(req));

    // Reset clears pending
    eint.reset();
    CHECK_FALSE(eint.pending_interrupt_request(req));
}

TEST_CASE("WaveA PCINT-01/02: PCIFR latches when pcmsk!=0 even if PCIE==0, reset clears") {
    PinMux pm {4};
    GpioPort portb {devices::atmega328p.ports[0], pm};
    PinChangeInterruptSharedState shared {};
    const auto& d = devices::atmega328p.pcints[0];
    PinChangeInterrupt pcint {"PCINT0", d, portb, shared, false};
    pcint.reset();

    pcint.write(d.pcicr_address, 0x00U); // PCIE disabled
    pcint.write(d.pcmsk_address, 0x01U); // Enable PCINT0 mask
    portb.set_input_levels(0x01U);
    pcint.tick(1);
    CHECK((pcint.read(d.pcifr_address) & d.pcifr_flag_mask) != 0U);

    pcint.reset();
    InterruptRequest req {};
    CHECK_FALSE(pcint.pending_interrupt_request(req));
}

TEST_CASE("WaveA CCL-01/02/03/07: CTRLB/C mapped, LUTnCTRLA protected, reset clears pending") {
    Ccl ccl {devices::atmega4809.ccl};
    ccl.reset();
    const auto& d = devices::atmega4809.ccl;

    // CCL-02: ctrlb and ctrlc are mapped
    ccl.write(d.luts[0].ctrlb_address, 0x55U);
    CHECK(ccl.read(d.luts[0].ctrlb_address) == 0x55U);
    ccl.write(d.luts[0].ctrlc_address, 0x03U);
    CHECK(ccl.read(d.luts[0].ctrlc_address) == 0x03U);

    // CCL-04: protected LUTnCTRLA bits cannot change while ENABLE=1, only ENABLE can clear
    ccl.write(d.luts[0].ctrla_address, 0x09U); // ENABLE=1, OUTEN=1
    ccl.write(d.luts[0].ctrla_address, 0x41U); // attempt to modify OUTEN/CLKSRC while enabled
    CHECK(ccl.read(d.luts[0].ctrla_address) == 0x09U);
    ccl.write(d.luts[0].ctrla_address, 0x00U); // clearing ENABLE is allowed
    CHECK((ccl.read(d.luts[0].ctrla_address) & 0x01U) == 0U);

    // CCL-07: reset clears pending interrupt
    ccl.reset();
    InterruptRequest req {};
    CHECK_FALSE(ccl.pending_interrupt_request(req));
}

TEST_CASE("WaveA EVSYS-01/04: STROBE reads 0x00 and recursion guard prevents overflow") {
    EventSystem evsys {devices::atmega4809.evsys};
    evsys.reset();
    const auto& d = devices::atmega4809.evsys;

    evsys.write(d.strobe_address, 0xFFU);
    CHECK(evsys.read(d.strobe_address) == 0x00U);

    int calls = 0;
    evsys.register_generator_callback(1, [&](bool lvl) {
        ++calls;
        if (lvl) evsys.trigger_event(1, true); // infinite cycle if unguarded
    });
    evsys.trigger_event(1, true);
    CHECK(calls > 0);
    CHECK(calls <= 10);
}

TEST_CASE("WaveA MVIO-01/02/03/04: STATUS read-only, hysteresis, interrupt state") {
    MvioDescriptor md {};
    md.intctrl_address = 0x0200U;
    md.intflags_address = 0x0201U;
    md.status_address = 0x0202U;
    md.vector_index = 5U;

    Mvio mvio {md};
    mvio.reset();

    // MVIO-03: STATUS is read-only
    const u8 initial_status = mvio.read(md.status_address);
    mvio.write(md.status_address, static_cast<u8>(~initial_status));
    CHECK(mvio.read(md.status_address) == initial_status);

    // MVIO-04: Schmitt hysteresis around 1.8V (1.85V rising, 1.75V falling)
    mvio.set_vddio2(1.80);
    mvio.tick(1);
    CHECK((mvio.read(md.status_address) & 0x01U) == 0U);
    mvio.set_vddio2(1.90);
    mvio.tick(1);
    CHECK((mvio.read(md.status_address) & 0x01U) == 1U);
    mvio.set_vddio2(1.80);
    mvio.tick(1);
    CHECK((mvio.read(md.status_address) & 0x01U) == 1U);
    mvio.write(md.intctrl_address, 0x01U); // enable falling-edge interrupt
    mvio.set_vddio2(1.70);
    mvio.tick(1);
    CHECK((mvio.read(md.status_address) & 0x01U) == 0U);

    // MVIO-01/02: interrupt pending tracks INTCTRL & INTFLAGS and clears on reset
    InterruptRequest req {};
    CHECK(mvio.pending_interrupt_request(req));
    mvio.reset();
    CHECK_FALSE(mvio.pending_interrupt_request(req));
}
