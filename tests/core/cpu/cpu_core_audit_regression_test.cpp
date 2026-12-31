#include "doctest.h"

#include <array>
#include <cstdint>
#include <vector>

#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/devices/atmega4809.hpp"
#include "vioavr/core/devices/attiny10.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/sync_engine.hpp"
#include "vioavr/core/tracing.hpp"
#include "vioavr/core/x86_assembler.hpp"

namespace {

using namespace vioavr::core;
using namespace vioavr::core::devices;

constexpr u16 enc_nop() { return 0x0000U; }
constexpr u16 enc_ldi(u8 rd, u8 k) {
    return static_cast<u16>(0xE000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_add(u8 rd, u8 rr) {
    return static_cast<u16>(0x0C00U | (rd << 4U) | (rr & 0x0FU) | ((rr & 0x10U) << 5U));
}
constexpr u16 enc_mov(u8 rd, u8 rr) {
    return static_cast<u16>(0x2C00U | (rd << 4U) | (rr & 0x0FU) | ((rr & 0x10U) << 5U));
}
constexpr u16 enc_movw(u8 rd_even, u8 rr_even) {
    return static_cast<u16>(0x0100U | ((rd_even / 2U) << 4U) | (rr_even / 2U));
}
constexpr u16 enc_mul(u8 rd, u8 rr) {
    return static_cast<u16>(0x9C00U | (rd << 4U) | (rr & 0x0FU) | ((rr & 0x10U) << 5U));
}
constexpr u16 enc_muls(u8 rd, u8 rr) {
    return static_cast<u16>(0x0200U | ((rd - 16U) << 4U) | (rr - 16U));
}
constexpr u16 enc_adiw(u8 pair, u8 k) {
    return static_cast<u16>(0x9600U | ((k & 0x30U) << 2U) | ((pair & 0x03U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_cpi(u8 rd, u8 k) {
    return static_cast<u16>(0x3000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_sbci(u8 rd, u8 k) {
    return static_cast<u16>(0x4000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_subi(u8 rd, u8 k) {
    return static_cast<u16>(0x5000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_ori(u8 rd, u8 k) {
    return static_cast<u16>(0x6000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_andi(u8 rd, u8 k) {
    return static_cast<u16>(0x7000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_cpse(u8 rd, u8 rr) {
    return static_cast<u16>(0x1000U | (rd << 4U) | (rr & 0x0FU) | ((rr & 0x10U) << 5U));
}
constexpr u16 enc_ldd_z(u8 rd, u8 q) {
    return static_cast<u16>(0x8000U | ((q & 0x20U) << 8U) | ((q & 0x18U) << 7U) | (rd << 4U) | (q & 0x07U));
}
constexpr u16 enc_std_z(u8 rr, u8 q) {
    return static_cast<u16>(0x8200U | ((q & 0x20U) << 8U) | ((q & 0x18U) << 7U) | (rr << 4U) | (q & 0x07U));
}
constexpr u16 enc_breq(i8 k) {
    return static_cast<u16>(0xF001U | ((static_cast<u16>(k) & 0x7FU) << 3U));
}
constexpr u16 enc_brne(i8 k) {
    return static_cast<u16>(0xF401U | ((static_cast<u16>(k) & 0x7FU) << 3U));
}
constexpr u16 enc_brcs(i8 k) {
    return static_cast<u16>(0xF000U | ((static_cast<u16>(k) & 0x7FU) << 3U));
}
constexpr u16 enc_brcc(i8 k) {
    return static_cast<u16>(0xF400U | ((static_cast<u16>(k) & 0x7FU) << 3U));
}
constexpr u16 enc_sec() { return 0x9408U; }
constexpr u16 enc_sez() { return 0x9418U; }

class NoopTraceHook final : public ITraceHook {
public:
    u32 count = 0;
    void on_instruction(u32, u16, std::string_view) noexcept override { ++count; }
    void on_interrupt(u8) noexcept override {}
    void on_sreg_write(u8) noexcept override {}
    void on_register_write(u8, u8) override {}
    void on_memory_read(u16, u8) override {}
    void on_memory_write(u16, u8) override {}
};

class CycleProbePeripheral final : public IoPeripheral {
public:
    explicit CycleProbePeripheral(u16 addr) : range_{addr, addr} {}
    [[nodiscard]] std::string_view name() const noexcept override { return "CYCLE_PROBE"; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override {
        return {&range_, 1};
    }
    [[nodiscard]] bool wants_tick() const noexcept override { return true; }
    void reset() noexcept override {
        ticked_cycles = 0;
        last_read_cycle = 0;
        last_write_cycle = 0;
        last_written_value = 0;
    }
    void tick(u64 elapsed_cycles) noexcept override { ticked_cycles += elapsed_cycles; }
    [[nodiscard]] u8 read(u16) noexcept override {
        last_read_cycle = ticked_cycles;
        return static_cast<u8>(ticked_cycles & 0xFFU);
    }
    void write(u16, u8 value) noexcept override {
        last_write_cycle = ticked_cycles;
        last_written_value = value;
    }

    AddressRange range_;
    u64 ticked_cycles = 0;
    u64 last_read_cycle = 0;
    u64 last_write_cycle = 0;
    u8 last_written_value = 0;
};

class CountingSyncEngine final : public SyncEngine {
public:
    u32 pause_checks = 0;
    u32 pauses = 0;
    void on_reset() noexcept override {}
    void on_cycles_advanced(u64, u64) noexcept override {}
    [[nodiscard]] bool should_pause(u64) const noexcept override {
        ++const_cast<CountingSyncEngine*>(this)->pause_checks;
        return true;
    }
    void wait_until_resumed() override { ++pauses; }
    void on_pin_state_changed(const PinStateChange&) noexcept override {}
    void resume() override {}
    [[nodiscard]] std::vector<PinStateChange> consume_pin_changes() override { return {}; }
};

} // namespace

TEST_CASE("CPU Core Audit: AVR8L unsupported opcodes are 1-cycle NOPs in step, run, and slow-path") {
    const std::vector<u16> prog = {
        enc_ldi(16, 0x12),
        enc_ldi(17, 0x34),
        enc_ldi(18, 0x56),
        enc_ldi(19, 0x78),
        enc_movw(18, 16),          // unsupported on AVR8L
        enc_mul(16, 17),           // unsupported on AVR8L
        enc_muls(16, 17),          // unsupported on AVR8L
        enc_adiw(0, 5),            // unsupported on AVR8L (r24:r25)
        enc_ldd_z(18, 3),          // unsupported on AVR8L (q != 0)
        0x9000U,                   // 2-word LDS unsupported on AVR8L -> 1-word NOP!
        enc_ldi(20, 0xAA),         // must execute right after 0x9000!
    };

    auto run_mode = [&](int mode) {
        MemoryBus bus(devices::attiny10);
        bus.load_flash(prog);
        AvrCpu cpu(bus);
        cpu.reset();
        NoopTraceHook hook;
        if (mode == 2) cpu.set_trace_hook(&hook);

        if (mode == 0) {
            for (size_t i = 0; i < prog.size(); ++i) cpu.step();
        } else {
            cpu.run(prog.size());
        }
        CHECK(cpu.program_counter() == prog.size());
        CHECK(cpu.cycles() == prog.size());
        CHECK(cpu.registers()[16] == 0x12);
        CHECK(cpu.registers()[17] == 0x34);
        CHECK(cpu.registers()[18] == 0x56);
        CHECK(cpu.registers()[19] == 0x78);
        CHECK(cpu.registers()[20] == 0xAA);
        CHECK(cpu.registers()[24] == 0x00);
        CHECK(cpu.sreg() == 0x00);
    };

    run_mode(0); // step()
    run_mode(1); // run() fast-path
    run_mode(2); // run() slow-path (trace_hook)
}

TEST_CASE("CPU Core Audit: AVR8L skip instructions treat 0x9000/0x940C as 1-word and protect r0..r15") {
    const std::vector<u16> prog = {
        enc_ldi(16, 0x55),
        enc_ldi(17, 0x55),
        enc_cpse(16, 17),          // skips 1 word on AVR8L (0x9000 is 1-word NOP)
        0x9000U,                   // skipped
        enc_ldi(18, 0x77),         // must execute!
        enc_add(0, 16),            // r0 is unimplemented on AVR8L
        enc_mov(5, 16),            // r5 is unimplemented on AVR8L
    };

    for (bool use_run : {false, true}) {
        MemoryBus bus(devices::attiny10);
        bus.load_flash(prog);
        AvrCpu cpu(bus);
        cpu.reset();
        cpu.write_data_bus(0x0000, 0x99);
        CHECK(cpu.registers()[0] == 0x00);

        if (use_run) {
            cpu.run(20);
        } else {
            while (cpu.state() == CpuState::running) cpu.step();
        }
        CHECK(cpu.registers()[18] == 0x77);
        CHECK(cpu.registers()[0] == 0x00);
        CHECK(cpu.registers()[5] == 0x00);
    }
}

TEST_CASE("CPU Core Audit: LDD/STD to I/O flushes pending_cycles in run() and handle_slow_path()") {
    // Use an unused extended I/O address on ATmega328P (0x00FF)
    constexpr u16 kProbeAddr = 0x00FFU;
    std::vector<u16> prog = {
        enc_ldi(30, static_cast<u8>(kProbeAddr & 0xFFU)), // ZL
        enc_ldi(31, static_cast<u8>(kProbeAddr >> 8U)),   // ZH
        enc_ldi(16, 0x42),
    };
    for (int i = 0; i < 10; ++i) prog.push_back(enc_nop());
    prog.push_back(enc_ldd_z(17, 0)); // reads probe at cycle 13
    for (int i = 0; i < 7; ++i) prog.push_back(enc_nop());
    prog.push_back(enc_std_z(16, 0)); // writes probe at cycle 22 (13 + 2 + 7)

    auto exec = [&](bool use_run, bool with_hook) {
        MemoryBus bus(devices::atmega328p);
        CycleProbePeripheral probe(kProbeAddr);
        bus.attach_peripheral(probe);
        bus.load_flash(prog);
        AvrCpu cpu(bus);
        cpu.reset();
        NoopTraceHook hook;
        if (with_hook) cpu.set_trace_hook(&hook);
        if (use_run) {
            cpu.run(100);
        } else {
            while (cpu.state() == CpuState::running) cpu.step();
        }
        return std::tuple{cpu.registers()[17], probe.last_read_cycle, probe.last_write_cycle, probe.last_written_value};
    };

    const auto ref = exec(false, false);
    CHECK(std::get<1>(ref) == 13U);
    CHECK(std::get<2>(ref) == 22U);
    CHECK(std::get<3>(ref) == 0x42U);
    CHECK(exec(true, false) == ref);
    CHECK(exec(true, true) == ref);
}

TEST_CASE("CPU Core Audit: MemoryBus tick_peripherals orders mid-batch events before ticking to target") {
    MemoryBus bus(devices::atmega328p);
    CycleProbePeripheral probe(0x00FFU);
    bus.attach_peripheral(probe);

    struct Ctx {
        CycleProbePeripheral* probe;
        MemoryBus* bus;
        u64 observed_probe_cycles = 999999U;
        u64 observed_bus_cycles = 999999U;
    } ctx{&probe, &bus};
    auto cb = [](u64, void* param) {
        auto* c = static_cast<Ctx*>(param);
        c->observed_probe_cycles = c->probe->ticked_cycles;
        c->observed_bus_cycles = c->bus->cpu_cycles();
    };
    bus.scheduler().schedule(10U, cb, &ctx);

    bus.tick_peripherals(50U, 0xFFU);

    CHECK(ctx.observed_probe_cycles == 10U);
    CHECK(ctx.observed_bus_cycles == 10U);
    CHECK(probe.ticked_cycles == 50U);
}

TEST_CASE("CPU Core Audit: MemoryBus write_data catches up target peripheral before write") {
    MemoryBus bus(devices::atmega328p);
    CycleProbePeripheral probe(0x00FFU);
    bus.attach_peripheral(probe);

    // Advance scheduler clock without ticking peripherals yet (lazy catch-up scenario)
    bus.scheduler().set_current_cycle(25U);
    CHECK(probe.ticked_cycles == 0U);

    bus.write_data(0x00FFU, 0x5AU);
    CHECK(probe.last_write_cycle == 25U);
    CHECK(probe.last_written_value == 0x5AU);
}

TEST_CASE("CPU Core Audit: 0x0000 sentinel does not collide with CpuControl or SPMCSR on AVR8X") {
    MemoryBus bus(devices::atmega4809);
    AvrCpu cpu(bus);
    cpu.reset();

    // ATmega4809 has io_range.begin == 0x0000 and spmcsr_address == 0U.
    CHECK(bus.device().spmcsr_address == 0U);
    const u8 orig_mcusr = cpu.cpu_control().mcusr();
    CHECK(cpu.cpu_control().read(0x0000U) == 0U);
    cpu.cpu_control().write(0x0000U, 0x00U);
    CHECK(cpu.cpu_control().mcusr() == orig_mcusr);

    // Writing to data_[0] with bit 0 set must not arm SPM lock or get masked by deferred NVM
    bus.data_space()[0] = 0xFFU;
    cpu.write_data_bus(0x0000U, 0xFFU);
    bus.execute_nvm_command(0x01U, 0U, 0U); // NOOP / short command
    bus.tick_peripherals(100U);
    CHECK(bus.data_space()[0] == 0xFFU);
}

TEST_CASE("CPU Core Audit: handle_slow_path BREQ/BRNE/BRCS/BRCC wrap PC modulo flash_size") {
    const auto desc = devices::attiny10; // 512 words
    std::vector<u16> prog(desc.flash_words, enc_nop());
    // PC 0: SEZ; PC 1: BREQ -3 -> (1 + 1 - 3) mod 512 = 511
    prog[0] = enc_sez();
    prog[1] = enc_breq(-3);
    // PC 511: SEC; wraps to 0? Place LDI r16, 0x99 at 511
    prog[desc.flash_words - 1] = enc_ldi(16, 0x99);

    MemoryBus bus(desc);
    bus.load_flash(prog);
    AvrCpu cpu(bus);
    cpu.reset();
    NoopTraceHook hook;
    cpu.set_trace_hook(&hook); // forces handle_slow_path inside run()

    cpu.run(4); // SEZ (1) + BREQ taken (2) + LDI at 511 (1) = 4 cycles
    CHECK(cpu.registers()[16] == 0x99U);
    CHECK(cpu.state() != CpuState::halted);

    // Also test BRCS wrap-around from PC 1 -> 511
    prog[0] = enc_sec();
    prog[1] = enc_brcs(-3);
    prog[desc.flash_words - 1] = enc_ldi(17, 0xAB);
    bus.load_flash(prog);
    cpu.reset();
    cpu.run(4);
    CHECK(cpu.registers()[17] == 0xABU);
}

TEST_CASE("CPU Core Audit: x86_assembler REX encodings for movabs, mov_membase8, and r8..r15 imm8/inc/dec") {
    using namespace vioavr::core::jit;

    {
        CodeBuffer buf;
        buf.movabs(Reg64::rax, 0x1122334455667788ULL);
        REQUIRE(buf.size() == 10);
        CHECK(buf.data()[0] == 0x48); // REX.W must be present for rax!
        CHECK(buf.data()[1] == 0xB8);
    }
    {
        CodeBuffer buf;
        buf.movabs(Reg64::r11, 0x1122334455667788ULL);
        REQUIRE(buf.size() == 10);
        CHECK(buf.data()[0] == 0x49); // REX.W | REX.B
        CHECK(buf.data()[1] == 0xBB);
    }
    {
        CodeBuffer buf;
        buf.mov_membase8(Reg8::r8b, Reg64::rax, 0);
        REQUIRE(buf.size() == 3);
        CHECK(buf.data()[0] == 0x44); // REX.R (src=r8b), NOT REX.B (0x41)!
        CHECK(buf.data()[1] == 0x88);
        CHECK(buf.data()[2] == 0x00);
    }
    {
        CodeBuffer buf;
        buf.mov_membase8(Reg8::r9b, Reg64::r10, 0);
        REQUIRE(buf.size() == 3);
        CHECK(buf.data()[0] == 0x45); // REX.R | REX.B
        CHECK(buf.data()[1] == 0x88);
        CHECK(buf.data()[2] == 0x0A);
    }
    {
        CodeBuffer buf;
        buf.add_imm8(Reg64::r9, 1);
        buf.sub_imm8(Reg64::r10, 2);
        buf.cmp_imm8(Reg64::r11, 3);
        buf.inc(Reg64::r12);
        buf.dec(Reg64::r13);
        // Each add/sub/cmp is 4 bytes (49 83 modrm imm8), each inc/dec is 3 bytes (49 FF modrm)
        REQUIRE(buf.size() == 18);
        CHECK(buf.data()[0] == 0x49);
        CHECK(buf.data()[4] == 0x49);
        CHECK(buf.data()[8] == 0x49);
        CHECK(buf.data()[12] == 0x49);
        CHECK(buf.data()[15] == 0x49);
    }
}

TEST_CASE("CPU Core Audit: Immediate ALU opcodes with K >= 0x40 match across step() and run()") {
    const std::vector<u16> prog = {
        enc_ldi(16, 0xA5),
        enc_cpi(16, 0xA5),   // K >= 0x80 (bucket 14)
        enc_subi(16, 0x55),  // K in 0x40..0x7F (bucket 21) -> 0x50
        enc_ori(16, 0xC3),   // K >= 0xC0 (bucket 27) -> 0xD3
        enc_andi(16, 0x7E),  // K in 0x40..0x7F (bucket 29) -> 0x52
        enc_sec(),
        enc_sbci(16, 0x41),  // K in 0x40..0x7F (bucket 17) -> 0x52 - 0x41 - 1 = 0x10
    };

    auto run_prog = [&](bool use_run) {
        MemoryBus bus(devices::atmega328p);
        bus.load_flash(prog);
        AvrCpu cpu(bus);
        cpu.reset();
        if (use_run) cpu.run(prog.size());
        else for (size_t i = 0; i < prog.size(); ++i) cpu.step();
        return std::pair{cpu.registers()[16], cpu.sreg()};
    };

    const auto s = run_prog(false);
    const auto r = run_prog(true);
    CHECK(s.first == 0x10U);
    CHECK(r == s);
}

TEST_CASE("CPU Core Audit: step() fast-path invokes SyncEngine synchronization") {
    const std::vector<u16> prog = {
        enc_ldi(16, 0x01),
        enc_nop(),
        enc_add(16, 16),
    };
    MemoryBus bus(devices::atmega328p);
    bus.load_flash(prog);
    AvrCpu cpu(bus);
    cpu.reset();
    CountingSyncEngine sync;
    cpu.set_sync_engine(&sync);

    cpu.step();
    cpu.step();
    cpu.step();

    CHECK(sync.pause_checks == 3U);
    CHECK(sync.pauses == 3U);
}
