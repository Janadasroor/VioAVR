#include "doctest.h"

#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/bridge_shm_server.hpp"
#include "vioavr/core/cpu_int.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/hc05.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/psc.hpp"
#include "vioavr/core/tc.hpp"
#include "vioavr/core/tce.hpp"
#include "vioavr/core/trace_buffer.hpp"
#include "vioavr/core/viospice_c.h"
#include "vioavr/core/watchdog_timer.hpp"

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace vioavr::core;

namespace {

bool range_covers(std::span<const AddressRange> ranges, u16 addr) {
    for (const auto& r : ranges) {
        if (addr >= r.begin && addr <= r.end) return true;
    }
    return false;
}

} // namespace

TEST_CASE("Wave E P0: TCE maps all 16-bit high bytes, buffer regs, and TEMP") {
    TceDescriptor desc{};
    desc.ctrla_address = 0x0A00;
    desc.ctrlb_address = 0x0A01;
    desc.ctrlc_address = 0x0A02;
    desc.ctrleclr_address = 0x0A04;
    desc.ctrleset_address = 0x0A05;
    desc.ctrlfclr_address = 0x0A06;
    desc.ctrlfset_address = 0x0A07;
    desc.evgenctrl_address = 0x0A08;
    desc.evctrl_address = 0x0A09;
    desc.intctrl_address = 0x0A0A;
    desc.intflags_address = 0x0A0B;
    desc.dbgctrl_address = 0x0A0E;
    desc.temp_address = 0x0A0F;
    desc.tcnt_address = 0x0A20;
    desc.period_address = 0x0A26;
    desc.cmp0_address = 0x0A28;
    desc.cmp1_address = 0x0A2A;
    desc.cmp2_address = 0x0A2C;
    desc.perbuf_address = 0x0A36;
    desc.cmp0buf_address = 0x0A38;
    desc.cmp1buf_address = 0x0A3A;
    desc.cmp2buf_address = 0x0A3C;

    Tce tce("TCE0", desc);
    const auto ranges = tce.mapped_ranges();
    REQUIRE(!ranges.empty());

    CHECK(range_covers(ranges, desc.temp_address));
    for (u16 base : {desc.tcnt_address, desc.period_address, desc.cmp0_address,
                     desc.cmp1_address, desc.cmp2_address, desc.perbuf_address,
                     desc.cmp0buf_address, desc.cmp1buf_address, desc.cmp2buf_address}) {
        CHECK(range_covers(ranges, base));
        CHECK(range_covers(ranges, static_cast<u16>(base + 1U)));
    }
}

TEST_CASE("Wave E P0: TraceBuffer(0) is a safe no-op") {
    const auto* dev = DeviceCatalog::find("ATmega328P");
    REQUIRE(dev != nullptr);
    MemoryBus bus(*dev);
    AvrCpu cpu(bus);
    cpu.reset();

    TraceBuffer tb(0);
    tb.set_cpu(&cpu);
    tb.on_instruction(0, 0x0000, "NOP");
    CHECK(tb.size() == 0);
    CHECK(tb.capacity() == 0);
    CHECK(tb.snapshots().empty());
    tb.clear();
    CHECK(tb.size() == 0);
}

TEST_CASE("Wave E P0: HC05 and C API reject null data with len > 0") {
    Hc05 hc05;
    hc05.inject_external_data(nullptr, 8);
    CHECK(hc05.read_injected_byte() == 0);

    VioSpiceHandle handle = vioavr_create("atmega328p");
    REQUIRE(handle != nullptr);
    vioavr_hc05_inject_data(handle, nullptr, 8);
    CHECK(vioavr_get_last_error_code(handle) == VIOAVR_ERR_INVALID_PARAM);
    vioavr_destroy(handle);
}

#if !defined(__APPLE__) && !defined(_WIN32)
TEST_CASE("Wave E P0: BridgeShmServer destructor synchronizes with run_loop exit") {
    const auto* dev = DeviceCatalog::find("ATmega328P");
    REQUIRE(dev != nullptr);

    auto server = std::make_unique<BridgeShmServer>(*dev, "wave_e_test");
    BridgeShmServer* raw = server.get();
    std::atomic<bool> exited{false};
    std::thread t([raw, &exited] {
        raw->run_loop();
        exited.store(true, std::memory_order_release);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    server.reset();
    t.join();
    CHECK(exited.load(std::memory_order_acquire));
}
#endif

TEST_CASE("Wave E P1: AvrCpu::run decrements io_stall_cycles once per stall cycle") {
    const auto* dev = DeviceCatalog::find("ATmega328P");
    REQUIRE(dev != nullptr);
    MemoryBus bus(*dev);
    AvrCpu cpu(bus);
    cpu.reset();

    std::vector<u16> code(16, 0x0000); // NOPs
    bus.load_flash(code);
    cpu.set_program_counter(0);
    bus.request_cpu_stall(10);

    const u64 start = cpu.cycles();
    cpu.run(10);
    CHECK(cpu.cycles() - start == 10);
    CHECK(bus.io_stall_cycles() == 0);
    CHECK(cpu.program_counter() == 0);
}

TEST_CASE("Wave E P1: XMEGA PMIC masks same/lower level and allows higher-priority nesting") {
    const auto* dev = DeviceCatalog::find("ATxmega128A1U");
    REQUIRE(dev != nullptr);
    MemoryBus bus(*dev);
    AvrCpu cpu(bus);

    auto pmic = std::make_unique<CpuInt>(dev->cpu_ints[0]);
    bus.attach_peripheral(*pmic);
    bus.set_cpu_int(pmic.get());

    TcDescriptor tcd{};
    tcd.ctrla_address = 0x0800;
    tcd.ctrlb_address = 0x0801;
    tcd.ctrlc_address = 0x0802;
    tcd.intctrla_address = 0x0806;
    tcd.intctrlb_address = 0x0807;
    tcd.intflags_address = 0x080C;
    tcd.cnt_address = 0x0820;
    tcd.period_address = 0x0826;
    tcd.cca_address = 0x0828;
    tcd.ovf_vector_index = 14;
    tcd.cca_vector_index = 16;

    auto tc = std::make_unique<Tc>("TCC0", tcd);
    bus.attach_peripheral(*tc);

    cpu.reset();
    cpu.set_state(CpuState::running);
    cpu.set_flag(SregFlag::interrupt, true);
    // Enable LO and HI levels in PMIC.CTRLA
    pmic->write(dev->cpu_ints[0].ctrla_address, 0x05U);
    // Configure OVF=LO (1), CCA=HI (3)
    tc->write(tcd.period_address, 1U);
    tc->write(tcd.period_address + 1, 0U);
    tc->write(tcd.cca_address, 5U);
    tc->write(tcd.cca_address + 1, 0U);
    tc->write(tcd.intctrla_address, 0x01U); // OVF LO
    tc->write(tcd.intctrlb_address, 0x03U); // CCA HI
    tc->write(tcd.ctrla_address, 0x01U);
    tc->tick(2); // triggers OVF (LO)

    // Service LO interrupt: PMIC.STATUS should have LOLVLEX (0x01)
    REQUIRE(cpu.service_interrupt_if_needed());
    CHECK((pmic->status() & 0x01U) != 0U);
    // Same-level LO interrupt must now be masked (no infinite self-reentry)
    InterruptRequest req{};
    CHECK(!bus.pending_interrupt_request(req, cpu.active_clock_domains()));

    // Trigger CCA (HI): must preempt LO!
    tc->write(tcd.period_address, 10U);
    tc->write(tcd.period_address + 1, 0U);
    tc->tick(6);
    CHECK(bus.pending_interrupt_request(req, cpu.active_clock_domains()));
    REQUIRE(cpu.service_interrupt_if_needed());
    CHECK((pmic->status() & 0x04U) != 0U);
    // HI blocks all maskable interrupts
    CHECK(!bus.pending_interrupt_request(req, cpu.active_clock_domains()));

    // RETI unwinds HI then LO
    pmic->on_reti();
    CHECK((pmic->status() & 0x04U) == 0U);
    CHECK((pmic->status() & 0x01U) != 0U);
    pmic->on_reti();
    CHECK(pmic->status() == 0U);
}

TEST_CASE("Wave E P1: WatchdogTimer::reset cancels pending scheduler callback") {
    const auto* dev = DeviceCatalog::find("ATmega328P");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->wdt_count > 0);
    MemoryBus bus(*dev);
    AvrCpu cpu(bus);
    WatchdogTimer wdt("WDT", dev->wdts[0], cpu);
    bus.attach_peripheral(wdt);
    cpu.reset();

    // Enable WDE with shortest timeout via timed sequence
    wdt.write(dev->wdts[0].wdtcsr_address, 0x18U); // WDCE | WDE
    wdt.write(dev->wdts[0].wdtcsr_address, 0x08U); // WDE, WDP=0

    // Reset must cancel the scheduled watchdog timeout so advancing does not trigger reset
    wdt.reset();
    cpu.set_program_counter(0x20);
    bus.tick_peripherals(500000, 0xFFU);
    CHECK(cpu.program_counter() == 0x20);
}
