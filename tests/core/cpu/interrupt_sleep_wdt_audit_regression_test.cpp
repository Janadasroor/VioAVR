#include "doctest.h"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/cpu_control.hpp"
#include "vioavr/core/cpu_int.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/devices/atmega4809.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/rstctrl.hpp"
#include "vioavr/core/slpctrl.hpp"
#include "vioavr/core/watchdog_timer.hpp"
#include "vioavr/core/wdt8x.hpp"
#include "vioavr/core/xmega_clkctrl.hpp"

#include <vector>

using namespace vioavr::core;
using namespace vioavr::core::devices;

namespace {

class MockIrqPeripheral final : public IoPeripheral {
public:
    explicit MockIrqPeripheral(u8 vector_idx) noexcept : vector_idx_(vector_idx) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "MOCK_IRQ"; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override { return {}; }
    void reset() noexcept override {
        pending_ = false;
        set_interrupt_pending(false);
    }
    void tick(u64) noexcept override {}
    [[nodiscard]] u8 read(u16) noexcept override { return 0U; }
    void write(u16, u8) noexcept override {}
    [[nodiscard]] bool supports_interrupt_mask() const noexcept override { return true; }

    void trigger() noexcept {
        pending_ = true;
        set_interrupt_pending(true);
    }

    [[nodiscard]] bool pending_interrupt_request(InterruptRequest& req) const noexcept override {
        if (!pending_) return false;
        req = {vector_idx_, 0U};
        return true;
    }

    [[nodiscard]] bool consume_interrupt_request(InterruptRequest& req) noexcept override {
        if (!pending_) return false;
        req = {vector_idx_, 0U};
        pending_ = false;
        set_interrupt_pending(false);
        return true;
    }

private:
    u8 vector_idx_;
    bool pending_{false};
};

}  // namespace

// -----------------------------------------------------------------------------
// 1. P0: Classic WatchdogTimer WDIE=1, WDE=1 (Interrupt + System Reset mode)
// -----------------------------------------------------------------------------
TEST_CASE("Audit P0: Classic WDT WDIE+WDE fires first interrupt then resets on second timeout") {
    Machine machine{atmega328p};
    auto& bus = machine.bus();
    auto& cpu = machine.cpu();

    // WDT vector on ATmega328P is index 6 -> word address 12 (0x000C)
    std::vector<u16> flash(32, 0x0000U); // NOPs
    flash[0] = 0x9478U; // SEI
    flash[1] = 0xCFFFU; // RJMP -1 (wait loop)
    // WDT ISR at word 12: LDI r20, 0x5A; RETI
    flash[12] = 0xE54AU; // LDI r20, 0x5A
    flash[13] = 0x9518U; // RETI
    bus.load_flash(flash);
    machine.reset();

    auto wdts = machine.peripherals_of_type<WatchdogTimer>();
    REQUIRE(!wdts.empty());
    WatchdogTimer* wdt = wdts[0];

    constexpr u16 WDTCSR = 0x0060U;
    // Enable Interrupt + System Reset mode: WDIE (0x40) | WDE (0x08), WDP=0 (16ms)
    bus.write_data(WDTCSR, 0x18U); // WDCE | WDE
    bus.write_data(WDTCSR, 0x48U); // WDIE | WDE, WDP=0

    cpu.step(); // SEI (sets 1-instruction interrupt delay)
    cpu.step(); // RJMP -1 (consumes interrupt delay)
    CHECK((cpu.sreg() & 0x80U) != 0U);

    // First timeout: WDIF=1, WDIE auto-cleared to 0, WDE stays 1, AND interrupt fires!
    wdt->complete_timeout();
    const u8 wdtcsr_after_first = bus.read_data(WDTCSR);
    CHECK((wdtcsr_after_first & 0x80U) != 0U); // WDIF=1
    CHECK((wdtcsr_after_first & 0x40U) == 0U); // WDIE=0
    CHECK((wdtcsr_after_first & 0x08U) != 0U); // WDE=1

    // Dispatch ISR
    cpu.step(); // vector to word 12
    CHECK(cpu.program_counter() == 12U);
    cpu.step(); // LDI r20, 0x5A
    CHECK(cpu.snapshot().gpr[20] == 0x5AU);
    cpu.step(); // RETI

    // Second timeout without re-enabling WDIE -> Watchdog System Reset!
    wdt->complete_timeout();
    CHECK(cpu.program_counter() == 0U);
    CHECK((cpu.cpu_control().mcusr() & MCUSR_WDRF) != 0U);
}

// -----------------------------------------------------------------------------
// 2. P0: WatchdogTimer & Wdt8x report ClockDomain::watchdog and wake Power-Down
// -----------------------------------------------------------------------------
TEST_CASE("Audit P0: WatchdogTimer and Wdt8x clock_domain is watchdog and wakes Power-Down") {
    {
        Machine machine{atmega328p};
        auto& bus = machine.bus();
        auto& cpu = machine.cpu();

        std::vector<u16> flash(32, 0x0000U);
        flash[0] = 0x9478U; // SEI
        flash[1] = 0x9588U; // SLEEP
        flash[2] = 0xCFFFU; // RJMP -1
        flash[12] = 0xE757U; // LDI r21, 0x77 (WDT ISR)
        flash[13] = 0x9518U; // RETI
        bus.load_flash(flash);
        machine.reset();

        auto wdts = machine.peripherals_of_type<WatchdogTimer>();
        REQUIRE(!wdts.empty());
        CHECK(wdts[0]->clock_domain() == ClockDomain::watchdog);

        // Configure Power-Down sleep (SMCR = 0x05: SM=010, SE=1)
        bus.write_data(0x0053U, 0x05U);
        // Enable WDT interrupt mode (WDIE=1)
        bus.write_data(0x0060U, 0x40U);

        cpu.step(); // SEI
        cpu.step(); // SLEEP
        CHECK(cpu.snapshot().state == CpuState::sleeping);

        // Trigger WDT timeout while in Power-Down (IO clock is gated off)
        wdts[0]->complete_timeout();
        cpu.step(); // Should wake and vector to WDT ISR!
        CHECK(cpu.snapshot().state == CpuState::running);
        CHECK(cpu.program_counter() == 12U);
    }

    {
        Machine m4809{atmega4809};
        auto wdts8x = m4809.peripherals_of_type<Wdt8x>();
        REQUIRE(!wdts8x.empty());
        CHECK(wdts8x[0]->clock_domain() == ClockDomain::watchdog);
        CHECK(wdts8x[0]->supports_interrupt_mask() == true);
    }
}

// -----------------------------------------------------------------------------
// 3. P0: AVR8X CPUINT preemption, SREG.I preservation, and LVL0EX/LVL1EX masking
// -----------------------------------------------------------------------------
TEST_CASE("Audit P0: AVR8X CPUINT preserves SREG.I, masks same-level, allows LVL1 preemption") {
    Machine machine{atmega4809};
    auto& bus = machine.bus();
    auto& cpu = machine.cpu();

    MockIrqPeripheral irq_lvl0_a{10};
    MockIrqPeripheral irq_lvl0_b{12};
    MockIrqPeripheral irq_lvl1{20};
    bus.attach_peripheral(irq_lvl0_a);
    bus.attach_peripheral(irq_lvl0_b);
    bus.attach_peripheral(irq_lvl1);

    std::vector<u16> flash(64, 0x0000U); // NOPs
    flash[0] = 0x9478U; // SEI
    flash[1] = 0x0000U; // NOP
    flash[2] = 0xCFFFU; // RJMP -1
    // Vector 10 -> word 20: NOP; RETI
    flash[20] = 0x0000U;
    flash[21] = 0x9518U;
    // Vector 12 -> word 24: RETI
    flash[24] = 0x9518U;
    // Vector 20 (LVL1) -> word 40: RETI
    flash[40] = 0x9518U;
    bus.load_flash(flash);
    machine.reset();

    constexpr u16 CPUINT_STATUS = 0x0111U;
    constexpr u16 CPUINT_LVL1VEC = 0x0113U;
    bus.write_data(CPUINT_LVL1VEC, 20U);

    cpu.step(); // SEI (sets interrupt_delay_ = 1)
    cpu.step(); // NOP (consumes interrupt_delay_)
    CHECK((cpu.sreg() & 0x80U) != 0U);

    // Trigger both Level 0 interrupts (10 and 12)
    irq_lvl0_a.trigger();
    irq_lvl0_b.trigger();

    // Vector 10 enters LVL0 ISR: SREG.I MUST remain 1, STATUS = 0x01 (LVL0EX)
    cpu.step();
    CHECK(cpu.program_counter() == 20U);
    CHECK((cpu.sreg() & 0x80U) != 0U);
    CHECK(bus.read_data(CPUINT_STATUS) == 0x01U);

    // Vector 12 is still pending, but LVL0EX must block it (step executes NOP at 20)
    cpu.step();
    CHECK(cpu.program_counter() == 21U);
    CHECK(bus.read_data(CPUINT_STATUS) == 0x01U);

    // Now trigger Level 1 (vector 20) -> MUST preempt LVL0 ISR!
    irq_lvl1.trigger();
    cpu.step();
    CHECK(cpu.program_counter() == 40U);
    CHECK(bus.read_data(CPUINT_STATUS) == 0x03U); // LVL1EX | LVL0EX

    // Execute RETI from LVL1 -> returns to 21, STATUS = 0x01, vector 12 still masked by LVL0EX
    cpu.step();
    CHECK(cpu.program_counter() == 21U);
    CHECK(bus.read_data(CPUINT_STATUS) == 0x01U);

    // Execute RETI from LVL0 -> returns to 2, STATUS = 0x00, interrupts_dirty_ set
    cpu.step();
    CHECK(cpu.program_counter() == 2U);
    CHECK(bus.read_data(CPUINT_STATUS) == 0x00U);

    // One instruction executes after RETI (interrupt_delay_ = 1), then vector 12 dispatches!
    cpu.step(); // RJMP -1 at word 2
    cpu.step(); // Dispatches waiting Level 0 vector 12!
    CHECK(cpu.program_counter() == 24U);
    CHECK(bus.read_data(CPUINT_STATUS) == 0x01U);
}

// -----------------------------------------------------------------------------
// 4. P0: AVR8X Compact Vector Table (CVT) maps 1=NMI, 2=LVL1, 3=LVL0
// -----------------------------------------------------------------------------
TEST_CASE("Audit P0: AVR8X CVT routes NMI to vec 1, LVL1 to vec 2, LVL0 to vec 3") {
    DeviceDescriptor dev = atmega4809;
    dev.boot_start_address = 0x4000U;
    Machine machine{dev};
    auto& bus = machine.bus();
    machine.reset();

    constexpr u16 CPU_CCP = 0x0034U;
    constexpr u16 CPUINT_CTRLA = 0x0110U;
    constexpr u16 CPUINT_LVL1VEC = 0x0113U;

    bus.write_data(CPUINT_LVL1VEC, 25U);
    bus.write_data(CPU_CCP, 0xD8U);
    bus.write_data(CPUINT_CTRLA, 0x20U); // CVT=1

    // ATmega4809 vector size = 4 bytes = 2 words
    CHECK(machine.cpu().interrupt_vector_word_address(1U) == 2U);  // NMI -> vec 1
    CHECK(machine.cpu().interrupt_vector_word_address(25U) == 4U); // LVL1 -> vec 2
    CHECK(machine.cpu().interrupt_vector_word_address(10U) == 6U); // LVL0 -> vec 3
    CHECK(machine.cpu().interrupt_vector_word_address(30U) == 6U); // LVL0 -> vec 3

    // Combine with IVSEL=1 (boot_start_address = 0x4000)
    bus.write_data(CPU_CCP, 0xD8U);
    bus.write_data(CPUINT_CTRLA, 0x60U); // CVT=1 | IVSEL=1
    CHECK(machine.cpu().interrupt_vector_word_address(1U) == 0x4002U);
    CHECK(machine.cpu().interrupt_vector_word_address(25U) == 0x4004U);
    CHECK(machine.cpu().interrupt_vector_word_address(10U) == 0x4006U);
}

// -----------------------------------------------------------------------------
// 5. P0: RstCtrl SWRR software reset + CCP protection
// -----------------------------------------------------------------------------
TEST_CASE("Audit P0: RstCtrl SWRR requires CCP and triggers CPU software reset") {
    Machine machine{atmega4809};
    auto& bus = machine.bus();
    auto& cpu = machine.cpu();

    // Program:
    //   0: LDI r16, 0xD8
    //   1: STS 0x0034, r16  (CPU_CCP = 0xD8)
    //   3: LDI r17, 0x01
    //   4: STS 0x0041, r17  (RSTCTRL_SWRR = 0x01)
    //   6: NOP
    std::vector<u16> flash = {
        0xED08U,          // LDI r16, 0xD8
        0x9300U, 0x0034U, // STS 0x0034, r16
        0xE011U,          // LDI r17, 0x01
        0x9310U, 0x0041U, // STS 0x0041, r17
        0x0000U           // NOP
    };
    bus.load_flash(flash);
    machine.reset();

    // Unprotected write to SWRR (0x0041) must be ignored
    bus.write_data(0x0041U, 0x01U);
    auto rsts = machine.peripherals_of_type<RstCtrl>();
    REQUIRE(!rsts.empty());
    CHECK(rsts[0]->software_reset_requested() == false);
    CHECK((rsts[0]->reset_flags() & RstCtrl::ResetCause::software) == 0U);

    // Execute CCP-protected SWRR write via CPU instructions
    cpu.step(); // LDI r16, 0xD8
    cpu.step(); // STS CPU_CCP, r16
    cpu.step(); // LDI r17, 0x01
    CHECK(cpu.snapshot().gpr[17] == 0x01U);
    cpu.step(); // STS RSTCTRL_SWRR, r17 -> triggers software reset!

    CHECK(cpu.program_counter() == 0U);
    CHECK(cpu.snapshot().gpr[17] == 0x00U); // GPR cleared by reset
    CHECK((rsts[0]->reset_flags() & RstCtrl::ResetCause::software) != 0U);
    // Sticky PORF preserved alongside SWRF
    CHECK((rsts[0]->reset_flags() & RstCtrl::ResetCause::power_on) != 0U);
}

// -----------------------------------------------------------------------------
// 6. P0: Sleep wake-up requires SREG.I = 1
// -----------------------------------------------------------------------------
TEST_CASE("Audit P0: Sleeping CPU stays asleep when SREG.I is 0 even with pending IRQ") {
    Machine machine{atmega4809};
    auto& bus = machine.bus();
    auto& cpu = machine.cpu();

    MockIrqPeripheral irq{10};
    bus.attach_peripheral(irq);

    std::vector<u16> flash(32, 0x0000U);
    flash[0] = 0x94F8U; // CLI
    flash[1] = 0x9588U; // SLEEP
    flash[2] = 0xCFFFU; // RJMP -1
    flash[20] = 0x9518U; // RETI (vector 10)
    bus.load_flash(flash);
    machine.reset();

    // Enable SLPCTRL (0x0050: SEN=1, SMODE=0 Idle)
    bus.write_data(0x0050U, 0x01U);
    cpu.step(); // CLI
    cpu.step(); // SLEEP
    CHECK(cpu.snapshot().state == CpuState::sleeping);

    // Raise interrupt while SREG.I = 0
    irq.trigger();
    for (int i = 0; i < 5; ++i) {
        cpu.step();
        CHECK(cpu.snapshot().state == CpuState::sleeping);
    }

    // Enabling SREG.I wakes CPU and dispatches ISR
    cpu.set_flag(SregFlag::interrupt, true);
    cpu.step();
    CHECK(cpu.snapshot().state == CpuState::running);
    CHECK(cpu.program_counter() == 20U);
}

// -----------------------------------------------------------------------------
// 7. P1: CPUINT round-robin wrap-around across top vector & CCP on CTRLA
// -----------------------------------------------------------------------------
TEST_CASE("Audit P1: CPUINT CTRLA is CCP-protected and round-robin wraps cleanly from n-1 to 1") {
    Machine machine{atmega4809};
    auto& bus = machine.bus();
    machine.reset();

    constexpr u16 CPU_CCP = 0x0034U;
    constexpr u16 CPUINT_CTRLA = 0x0110U;

    // Without CCP unlock, CTRLA write must be ignored
    bus.write_data(CPUINT_CTRLA, 0x01U);
    CHECK(bus.read_data(CPUINT_CTRLA) == 0x00U);

    // With CCP unlock, enable round-robin
    bus.write_data(CPU_CCP, 0xD8U);
    bus.write_data(CPUINT_CTRLA, 0x01U);
    CHECK(bus.read_data(CPUINT_CTRLA) == 0x01U);

    auto* cpuint = bus.cpu_int();
    REQUIRE(cpuint != nullptr);
    const u8 top_vec = static_cast<u8>(bus.device().interrupt_vector_count - 1U);

    MockIrqPeripheral irq_1{1};
    MockIrqPeripheral irq_2{2};
    MockIrqPeripheral irq_top{top_vec};
    bus.attach_peripheral(irq_1);
    bus.attach_peripheral(irq_2);
    bus.attach_peripheral(irq_top);

    // Acknowledge the top-most vector -> next highest priority must wrap to vector 1 (not 0)
    cpuint->on_interrupt_acknowledged(top_vec);
    irq_1.trigger();
    irq_2.trigger();
    irq_top.trigger();

    InterruptRequest req{};
    REQUIRE(bus.consume_interrupt_request(req, 0xFFU));
    CHECK(req.vector_index == 1U);

    // Now vector 2 should beat top_vec
    REQUIRE(bus.consume_interrupt_request(req, 0xFFU));
    CHECK(req.vector_index == 2U);
}

// -----------------------------------------------------------------------------
// 8. P1: XMEGA sleep clock domain mapping in active_clock_domains()
// -----------------------------------------------------------------------------
TEST_CASE("Audit P1: XMEGA sleep modes map SMODE=2,3,6,7 clock domains accurately") {
    DeviceDescriptor dev = atmega4809;
    MemoryBus bus{dev};
    AvrCpu cpu{bus};
    SlpCtrl slp{SlpctrlDescriptor{.ctrla_address = 0x0048U}};
    XmegaClkCtrl xclk{0x40U, 0x41U, 0x42U, 0x43U, 0U, 0U, 0x50U, 0x51U};
    bus.attach_peripheral(slp);
    bus.attach_peripheral(xclk);
    cpu.set_slp_ctrl(&slp);
    cpu.set_xmega_clk_ctrl(&xclk);

    std::vector<u16> flash = {0x9588U, 0xCFFFU}; // SLEEP; RJMP -1
    bus.load_flash(flash);

    auto check_mode = [&](u8 smode, bool expect_io, bool expect_async) {
        cpu.reset();
        // SMODE in bits [3:1], SEN in bit 0
        bus.write_data(0x0048U, static_cast<u8>((smode << 1U) | 0x01U));
        cpu.step(); // SLEEP
        REQUIRE(cpu.snapshot().state == CpuState::sleeping);
        const u8 dom = cpu.active_clock_domains();
        CHECK((dom & static_cast<u8>(ClockDomain::watchdog)) != 0U);
        CHECK(((dom & static_cast<u8>(ClockDomain::io)) != 0U) == expect_io);
        CHECK(((dom & static_cast<u8>(ClockDomain::async_timer)) != 0U) == expect_async);
    };

    check_mode(0U, true, true);   // Idle
    check_mode(2U, false, false); // Power-down
    check_mode(3U, false, true);  // Power-save (async timer running)
    check_mode(6U, false, false); // Standby
    check_mode(7U, false, true);  // Extended Standby (async timer running)
}

// -----------------------------------------------------------------------------
// 9. P1: Classic oscillator startup latency reads runtime bus.fuse(0)
// -----------------------------------------------------------------------------
TEST_CASE("Audit P1: Classic Power-Down wake latency reflects runtime bus.set_fuse(0)") {
    Machine machine{atmega328p};
    auto& bus = machine.bus();
    auto& cpu = machine.cpu();

    bus.load_flash(std::vector<u16>{0x9588U, 0xCFFFU});
    machine.reset();
    // Power-Down mode
    bus.write_data(0x0053U, 0x05U);

    // Internal RC (CKSEL = 0x02) -> 6 cycles startup
    bus.set_fuse(0, 0xE2U);
    CHECK(cpu.get_sleep_wake_latency() == 6U);

    // Full-swing / low-power crystal with SUT=11, CKSEL0=1 -> 16384 cycles startup
    bus.set_fuse(0, 0xFFU);
    CHECK(cpu.get_sleep_wake_latency() == 16384U);
}

// -----------------------------------------------------------------------------
// 10. P1: Classic WatchdogTimer edge cases (WDIF W1C, prescaler, MCUSR.WDRF)
// -----------------------------------------------------------------------------
TEST_CASE("Audit P1: Classic WDT timed WDIF clear, CLKPR scaling, and MCUSR.WDRF WDE override") {
    Machine machine{atmega328p};
    auto& bus = machine.bus();
    auto& cpu = machine.cpu();
    bus.load_flash(std::vector<u16>{0xCFFFU});
    machine.reset();

    auto wdts = machine.peripherals_of_type<WatchdogTimer>();
    REQUIRE(!wdts.empty());
    WatchdogTimer* wdt = wdts[0];
    constexpr u16 WDTCSR = 0x0060U;
    constexpr u16 CLKPR = 0x0061U;

    // 10a. CLKPR prescaler scales get_timeout_cycles() via cycles_per_second()
    const u32 cycles_div1 = wdt->get_timeout_cycles();
    bus.write_data(CLKPR, 0x80U); // CLKPCE
    bus.write_data(CLKPR, 0x02U); // div 4
    const u32 cycles_div4 = wdt->get_timeout_cycles();
    CHECK(cycles_div4 == cycles_div1 / 4U);

    // 10b. Timed write honors WDIF W1C
    bus.write_data(WDTCSR, 0x40U); // WDIE=1
    wdt->complete_timeout();
    CHECK((bus.read_data(WDTCSR) & 0x80U) != 0U); // WDIF=1
    bus.write_data(WDTCSR, 0x18U); // WDCE | WDE
    bus.write_data(WDTCSR, 0x80U); // Clear WDIF + disable WDE/WDIE in timed write
    CHECK((bus.read_data(WDTCSR) & 0x80U) == 0U); // WDIF cleared!

    // 10c. MCUSR.WDRF forces WDE=1 on both read and write until WDRF is cleared
    cpu.reset(ResetCause::watchdog);
    CHECK((cpu.cpu_control().mcusr() & MCUSR_WDRF) != 0U);
    CHECK((bus.read_data(WDTCSR) & 0x08U) != 0U); // WDE reads 1 immediately after WDT reset
    bus.write_data(WDTCSR, 0x18U); // WDCE | WDE
    bus.write_data(WDTCSR, 0x00U); // Attempt to clear WDE while WDRF=1
    CHECK((bus.read_data(WDTCSR) & 0x08U) != 0U); // WDE forced 1!

    // Clear MCUSR.WDRF (write 0 to MCUSR at 0x54 on ATmega328P), then WDE can be cleared
    bus.write_data(0x0054U, 0x00U);
    CHECK((cpu.cpu_control().mcusr() & MCUSR_WDRF) == 0U);
    bus.write_data(WDTCSR, 0x18U); // WDCE | WDE
    bus.write_data(WDTCSR, 0x00U);
    CHECK((bus.read_data(WDTCSR) & 0x08U) == 0U);
}

// -----------------------------------------------------------------------------
// 11. P1: Wdt8x STATUS.LOCK, prescaled clock, and WDR config persistence
// -----------------------------------------------------------------------------
TEST_CASE("Audit P1: Wdt8x STATUS.LOCK blocks CTRLA, prescaler scales timeout, CTRLA persists across WDR") {
    Machine machine{atmega4809};
    auto& bus = machine.bus();
    auto& cpu = machine.cpu();
    bus.load_flash(std::vector<u16>{0xCFFFU});
    machine.reset();

    auto wdts = machine.peripherals_of_type<Wdt8x>();
    auto rsts = machine.peripherals_of_type<RstCtrl>();
    REQUIRE(!wdts.empty());
    REQUIRE(!rsts.empty());
    Wdt8x* wdt = wdts[0];

    constexpr u16 CPU_CCP = 0x0034U;
    constexpr u16 WDT_CTRLA = 0x0100U;
    constexpr u16 WDT_STATUS = 0x0101U;

    // Default ATmega4809 prescaler is div-6 (20MHz / 6 = 3,333,333 Hz).
    // Period 1 = 8ms = freq / 125 = 26,666 cycles (NOT 160,000 cycles!).
    bus.write_data(CPU_CCP, 0xD8U);
    bus.write_data(WDT_CTRLA, 0x01U);

    // Lock WDT via CCP-protected STATUS.LOCK (bit 7)
    bus.write_data(CPU_CCP, 0xD8U);
    bus.write_data(WDT_STATUS, 0x80U);
    CHECK((bus.read_data(WDT_STATUS) & 0x80U) != 0U);

    // Attempt to disable WDT while locked -> must be ignored!
    bus.write_data(CPU_CCP, 0xD8U);
    bus.write_data(WDT_CTRLA, 0x00U);
    CHECK(bus.read_data(WDT_CTRLA) == 0x01U);

    // Tick 27,000 cycles -> triggers WDT reset at 3.333MHz!
    wdt->tick(27000U);
    CHECK((rsts[0]->reset_flags() & RstCtrl::ResetCause::watchdog) != 0U);
    // WDT CTRLA must persist across Watchdog Reset
    CHECK(bus.read_data(WDT_CTRLA) == 0x01U);
    // Sticky PORF + WDRF
    CHECK((rsts[0]->reset_flags() & RstCtrl::ResetCause::power_on) != 0U);
}

// -----------------------------------------------------------------------------
// 12. P1: Sticky MCUSR flags across non-POR resets on classic AVR
// -----------------------------------------------------------------------------
TEST_CASE("Audit P1: Classic MCUSR preserves prior flags across non-POR resets") {
    Machine machine{atmega328p};
    auto& cpu = machine.cpu();
    machine.reset(ResetCause::power_on);
    CHECK(cpu.cpu_control().mcusr() == MCUSR_PORF);

    cpu.reset(ResetCause::external);
    CHECK(cpu.cpu_control().mcusr() == static_cast<u8>(MCUSR_PORF | MCUSR_EXTRF));

    cpu.reset(ResetCause::watchdog);
    CHECK(cpu.cpu_control().mcusr() == static_cast<u8>(MCUSR_PORF | MCUSR_EXTRF | MCUSR_WDRF));

    // Fresh power-on reset resets MCUSR to PORF only
    cpu.reset(ResetCause::power_on);
    CHECK(cpu.cpu_control().mcusr() == MCUSR_PORF);
}
