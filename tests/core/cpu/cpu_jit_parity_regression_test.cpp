#include "doctest.h"

#ifdef VIOAVR_HAVE_JIT

#include <array>
#include <cstdint>
#include <vector>

#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/device.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/devices/attiny10.hpp"
#include "vioavr/core/devices/attiny13.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/avr_jit.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"

namespace {

using namespace vioavr::core;
using namespace vioavr::core::devices;

// AVR instruction encoders
constexpr u16 enc_nop() { return 0x0000U; }
constexpr u16 enc_ldi(u8 rd, u8 k) {
    return static_cast<u16>(0xE000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_add(u8 rd, u8 rr) {
    return static_cast<u16>(0x0C00U | (rd << 4U) | (rr & 0x0FU) | ((rr & 0x10U) << 5U));
}
constexpr u16 enc_subi(u8 rd, u8 k) {
    return static_cast<u16>(0x5000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_movw(u8 rd_even, u8 rr_even) {
    return static_cast<u16>(0x0100U | ((rd_even / 2U) << 4U) | (rr_even / 2U));
}
constexpr u16 enc_mul(u8 rd, u8 rr) {
    return static_cast<u16>(0x9C00U | (rd << 4U) | (rr & 0x0FU) | ((rr & 0x10U) << 5U));
}
constexpr u16 enc_adiw(u8 pair, u8 k) {
    return static_cast<u16>(0x9600U | ((k & 0x30U) << 2U) | ((pair & 0x03U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_in(u8 rd, u8 io) {
    return static_cast<u16>(0xB000U | (rd << 4U) | ((io & 0x30U) << 5U) | (io & 0x0FU));
}
constexpr u16 enc_out(u8 rr, u8 io) {
    return static_cast<u16>(0xB800U | (rr << 4U) | ((io & 0x30U) << 5U) | (io & 0x0FU));
}
constexpr u16 enc_lds(u8 rd) { return static_cast<u16>(0x9000U | (rd << 4U)); }
constexpr u16 enc_sts(u8 rr) { return static_cast<u16>(0x9200U | (rr << 4U)); }
constexpr u16 enc_ldd_z(u8 rd, u8 q) {
    return static_cast<u16>(0x8000U | ((q & 0x20U) << 8U) | ((q & 0x18U) << 7U) | (rd << 4U) | (q & 0x07U));
}
constexpr u16 enc_std_z(u8 rr, u8 q) {
    return static_cast<u16>(0x8200U | ((q & 0x20U) << 8U) | ((q & 0x18U) << 7U) | (rr << 4U) | (q & 0x07U));
}
constexpr u16 enc_push(u8 rr) { return static_cast<u16>(0x920FU | (rr << 4U)); }
constexpr u16 enc_pop(u8 rd) { return static_cast<u16>(0x900FU | (rd << 4U)); }
constexpr u16 enc_sbi(u8 io, u8 bit) { return static_cast<u16>(0x9A00U | ((io & 0x1FU) << 3U) | (bit & 0x07U)); }
constexpr u16 enc_sbis(u8 io, u8 bit) { return static_cast<u16>(0x9B00U | ((io & 0x1FU) << 3U) | (bit & 0x07U)); }
constexpr u16 enc_sbic(u8 io, u8 bit) { return static_cast<u16>(0x9900U | ((io & 0x1FU) << 3U) | (bit & 0x07U)); }
constexpr u16 enc_sbrc(u8 rd, u8 bit) { return static_cast<u16>(0xFC00U | (rd << 4U) | (bit & 0x07U)); }
constexpr u16 enc_sbrs(u8 rd, u8 bit) { return static_cast<u16>(0xFE00U | (rd << 4U) | (bit & 0x07U)); }
constexpr u16 enc_rjmp(int16_t disp) { return static_cast<u16>(0xC000U | (static_cast<u16>(disp) & 0x0FFFU)); }
constexpr u16 enc_brne(int8_t disp) {
    return static_cast<u16>(0xF401U | ((static_cast<u16>(disp) & 0x7FU) << 3U));
}
constexpr u16 enc_reti() { return 0x9518U; }
constexpr u16 enc_wdr() { return 0x95A8U; }
constexpr u16 enc_spm() { return 0x95E8U; }

struct RunSnapshot {
    std::array<u8, 32> gpr{};
    u8 sreg{};
    u16 sp{};
    u32 pc{};
    u64 cycles{};
    u64 instructions{};
    u64 jit_execs{};
};

HexImage make_image(const std::vector<u16>& words, u32 entry_word = 0U) {
    return HexImage{.flash_words = words, .entry_word = entry_word};
}

RunSnapshot run_program(const DeviceDescriptor& dev,
                        const HexImage& img,
                        u64 cycle_budget,
                        bool jit_enabled,
                        std::vector<u8>* sram_out = nullptr,
                        u16 sram_addr = 0,
                        size_t sram_len = 0,
                        u16 io_probe_addr = 0,
                        u8* io_probe_out = nullptr) {
    Machine m(dev);
    m.cpu().enable_jit(jit_enabled);
    m.bus().load_image(img);
    m.run(cycle_budget);

    const auto cs = m.cpu().snapshot();
    RunSnapshot snap;
    snap.gpr = cs.gpr;
    snap.sreg = cs.sreg;
    snap.sp = cs.stack_pointer;
    snap.pc = cs.program_counter;
    snap.cycles = cs.cycles;
    snap.instructions = cs.instructions_executed;
    snap.jit_execs = m.cpu().jit_debug_stats().execute_count;

    if (sram_out != nullptr && sram_len > 0) {
        sram_out->resize(sram_len);
        for (size_t i = 0; i < sram_len; ++i) {
            (*sram_out)[i] = m.bus().read_data(static_cast<u16>(sram_addr + i));
        }
    }
    if (io_probe_out != nullptr && io_probe_addr != 0U) {
        *io_probe_out = m.bus().read_data(io_probe_addr);
    }
    return snap;
}

void assert_parity(const RunSnapshot& interp, const RunSnapshot& jit) {
    CHECK(jit.jit_execs > 0U);
    for (u8 i = 0; i < 32; ++i) {
        CAPTURE(i);
        CHECK(jit.gpr[i] == interp.gpr[i]);
    }
    CHECK(jit.sreg == interp.sreg);
    CHECK(jit.sp == interp.sp);
    CHECK(jit.pc == interp.pc);
    CHECK(jit.cycles == interp.cycles);
    CHECK(jit.instructions == interp.instructions);
}

} // namespace

TEST_CASE("JIT parity P0-1: sph_address == 0 on ATtiny13 does not alias R0") {
    // ATtiny13 has sph_address == 0x00U; data address 0x0000 must access R0, not SPH.
    std::vector<u16> prog = {
        enc_ldi(16, 0x5AU),
        enc_sts(16), 0x0000U,       // STS 0x0000, r16  -> R0 = 0x5A
        enc_lds(17), 0x0000U,       // LDS r17, 0x0000  -> r17 = R0 (0x5A)
        enc_ldi(30, 0x00U),         // ZL = 0
        enc_ldi(31, 0x00U),         // ZH = 0
        enc_ldd_z(18, 0),           // LDD r18, Z+0     -> r18 = R0 (0x5A)
        enc_ldi(19, 0xA5U),
        enc_std_z(19, 0),           // STD Z+0, r19     -> R0 = 0xA5
        enc_lds(20), 0x0000U,       // LDS r20, 0x0000  -> r20 = 0xA5
    };
    HexImage img = make_image(prog);
    auto interp = run_program(attiny13, img, 40, false);
    auto jit = run_program(attiny13, img, 40, true);

    assert_parity(interp, jit);
    CHECK(jit.gpr[0] == 0xA5U);
    CHECK(jit.gpr[17] == 0x5AU);
    CHECK(jit.gpr[18] == 0x5AU);
    CHECK(jit.gpr[20] == 0xA5U);
}

TEST_CASE("JIT parity P0-2 & P1-9: AvrJit rejects AVR8L unsupported opcodes and uses 1-word skip") {
    jit::AvrJit jit;
    jit.set_avr8l(true);

    // Every AVR8L-unsupported opcode must return false (fallback to interpreter)
    const std::vector<u16> unsupported = {
        enc_movw(18, 16),
        enc_mul(16, 17),
        enc_adiw(0, 5),
        0x9705U,        // SBIW
        0x940CU,        // JMP
        0x940EU,        // CALL
        enc_lds(20),    // 2-word LDS
        enc_sts(20),    // 2-word STS
        enc_ldd_z(16, 3), // LDD Z+3 (q != 0)
        enc_std_z(16, 3), // STD Z+3 (q != 0)
    };
    for (u16 op : unsupported) {
        u16 flash[2] = {op, 0x0000U};
        CAPTURE(op);
        CHECK_FALSE(jit.translate(0, flash, 2, 0x3FU, 0x00U));
    }

    // SBRS over 0x9000 in AVR8L mode must treat 0x9000 as 1 word (skip to PC=2, 2 cycles)
    u16 skip_flash[4] = {enc_sbrs(24, 0), enc_lds(20), enc_ldi(21, 0x77U), enc_nop()};
    CHECK(jit.translate(0, skip_flash, 4, 0x3FU, 0x00U));
    MemoryBus bus(attiny10);
    jit::JitState st{};
    st.bus = &bus;
    st.gpr[24] = 0x01U;
    jit.execute(0, &st);
    CHECK(st.pc == 2U);
    CHECK(st.cycles == 2U);
    CHECK(st.instructions_executed == 1U);
}

TEST_CASE("JIT parity P0-3: mid-block peripheral read & write cycle accuracy (TCNT0)") {
    // ATmega328P: TCCR0B = io 0x25 (data 0x45), TCNT0 = io 0x26 (data 0x46)
    std::vector<u16> prog = {
        enc_ldi(16, 0x01U),         // CS00=1 (prescaler /1)
        enc_out(16, 0x25U),         // OUT TCCR0B, r16
    };
    for (int i = 0; i < 20; ++i) prog.push_back(enc_nop());
    prog.push_back(enc_in(17, 0x26U));   // IN r17, TCNT0 (must see all 20 NOPs!)
    prog.push_back(enc_ldi(18, 0x00U));
    prog.push_back(enc_out(18, 0x26U));  // OUT TCNT0, 0
    for (int i = 0; i < 10; ++i) prog.push_back(enc_nop());
    prog.push_back(enc_in(19, 0x26U));   // IN r19, TCNT0 (must see 10 NOPs since reset!)
    prog.push_back(enc_nop());

    HexImage img = make_image(prog);
    auto interp = run_program(atmega328p, img, 60, false);
    auto jit = run_program(atmega328p, img, 60, true);

    assert_parity(interp, jit);
    CHECK(jit.gpr[17] >= 20U);
    CHECK(jit.gpr[19] >= 10U);
    CHECK(jit.gpr[19] < jit.gpr[17]);
}

TEST_CASE("JIT parity P0-4: OUT SREG enabling I exits block and enforces 1-insn interrupt delay") {
    // ATmega328P Timer0 OVF vector is word address 0x0020 (vector 16 * 2 words)
    // TIFR0 = io 0x15 (data 0x35), TIMSK0 = data 0x6E, TCCR0B = io 0x25, TCNT0 = io 0x26, SREG = io 0x3F
    std::vector<u16> prog(0x28, enc_nop());
    size_t pc = 0;
    prog[pc++] = enc_ldi(16, 0x01U);
    prog[pc++] = enc_sts(16); prog[pc++] = 0x006EU; // TIMSK0 = TOIE0
    prog[pc++] = enc_ldi(16, 0xFEU);
    prog[pc++] = enc_out(16, 0x26U);                // TCNT0 = 0xFE
    prog[pc++] = enc_ldi(16, 0x01U);
    prog[pc++] = enc_out(16, 0x25U);                // TCCR0B = /1
    for (int i = 0; i < 6; ++i) prog[pc++] = enc_nop(); // wait for TOV0 to set while I=0
    prog[pc++] = enc_ldi(16, 0x80U);
    prog[pc++] = enc_out(16, 0x3FU);                // OUT SREG, 0x80 -> enable I
    prog[pc++] = enc_ldi(20, 0xAAU);                // MUST execute during 1-insn delay before ISR
    prog[pc++] = enc_ldi(21, 0xBBU);                // executes AFTER ISR returns
    prog[pc++] = enc_rjmp(-1);                      // halt loop

    // ISR at word 0x20: record r20 into r22 (proves r20 ran before ISR) and r21 into r23 (proves r21 had not yet run)
    size_t isr = 0x20;
    prog[isr++] = enc_add(22, 20);                  // r22 = r20 (0xAA)
    prog[isr++] = enc_add(23, 21);                  // r23 = r21 (0x00)
    prog[isr++] = enc_ldi(16, 0x00U);
    prog[isr++] = enc_out(16, 0x25U);               // stop Timer0
    prog[isr++] = enc_reti();

    HexImage img = make_image(prog);
    auto interp = run_program(atmega328p, img, 80, false);
    auto jit = run_program(atmega328p, img, 80, true);

    assert_parity(interp, jit);
    CHECK(jit.gpr[22] == 0xAAU);
    CHECK(jit.gpr[23] == 0x00U);
    CHECK(jit.gpr[21] == 0xBBU);
}

TEST_CASE("JIT parity P0-4b: dynamic STD Z+0 writing SREG (I=1) early-exits block") {
    std::vector<u16> prog(0x28, enc_nop());
    size_t pc = 0;
    prog[pc++] = enc_ldi(16, 0x01U);
    prog[pc++] = enc_sts(16); prog[pc++] = 0x006EU; // TIMSK0 = TOIE0
    prog[pc++] = enc_ldi(16, 0xFEU);
    prog[pc++] = enc_out(16, 0x26U);                // TCNT0 = 0xFE
    prog[pc++] = enc_ldi(16, 0x01U);
    prog[pc++] = enc_out(16, 0x25U);                // TCCR0B = /1
    for (int i = 0; i < 6; ++i) prog[pc++] = enc_nop();
    prog[pc++] = enc_ldi(30, 0x5FU);                // ZL = SREG data address
    prog[pc++] = enc_ldi(31, 0x00U);                // ZH = 0
    prog[pc++] = enc_ldi(16, 0x80U);
    prog[pc++] = enc_std_z(16, 0);                  // STD Z+0, r16 -> SREG = 0x80
    prog[pc++] = enc_ldi(20, 0xCCU);                // runs during 1-insn delay
    prog[pc++] = enc_ldi(21, 0xDDU);                // runs after ISR
    prog[pc++] = enc_rjmp(-1);

    size_t isr = 0x20;
    prog[isr++] = enc_add(22, 20);                  // r22 = 0xCC
    prog[isr++] = enc_add(23, 21);                  // r23 = 0x00
    prog[isr++] = enc_ldi(16, 0x00U);
    prog[isr++] = enc_out(16, 0x25U);
    prog[isr++] = enc_reti();

    HexImage img = make_image(prog);
    auto interp = run_program(atmega328p, img, 80, false);
    auto jit = run_program(atmega328p, img, 80, true);

    assert_parity(interp, jit);
    CHECK(jit.gpr[22] == 0xCCU);
    CHECK(jit.gpr[23] == 0x00U);
    CHECK(jit.gpr[21] == 0xDDU);
}

TEST_CASE("JIT parity P0-5: CLKPR 4-cycle unlock window respects live mid-block cycles") {
    // ATmega328P CLKPR is at data address 0x0061.
    // First sequence: write 0x80 then immediately write 0x02 (within 4 cycles -> accepted).
    // Second sequence: write 0x80, then 8 NOPs, then write 0x04 (expired -> rejected, stays 0x02).
    std::vector<u16> prog = {
        enc_ldi(16, 0x80U),
        enc_ldi(17, 0x02U),
        enc_sts(16), 0x0061U,       // CLKPR = CLKPCE
        enc_sts(17), 0x0061U,       // CLKPR = 0x02 (within 4 cycles -> accepted)
        enc_sts(16), 0x0061U,       // CLKPR = CLKPCE
        enc_nop(), enc_nop(), enc_nop(), enc_nop(),
        enc_nop(), enc_nop(), enc_nop(), enc_nop(),
        enc_ldi(18, 0x04U),
        enc_sts(18), 0x0061U,       // CLKPR = 0x04 (expired -> ignored)
        enc_lds(19), 0x0061U,       // read back CLKPR -> must be 0x02
    };
    HexImage img = make_image(prog);
    u8 clkpr_interp = 0, clkpr_jit = 0;
    auto interp = run_program(atmega328p, img, 60, false, nullptr, 0, 0, 0x0061U, &clkpr_interp);
    auto jit = run_program(atmega328p, img, 60, true, nullptr, 0, 0, 0x0061U, &clkpr_jit);

    assert_parity(interp, jit);
    CHECK((jit.gpr[19] & 0x0FU) == 0x02U);
    CHECK((clkpr_jit & 0x0FU) == (clkpr_interp & 0x0FU));
}

TEST_CASE("JIT parity P0-5b: SPMCSR spm_lock_timeout expires mid-block") {
    // ATmega328P SPMCSR = io 0x37 (data 0x57). Writing SPMEN then 8 NOPs before SPM must time out.
    std::vector<u16> prog = {
        enc_ldi(16, 0x01U),
        enc_out(16, 0x37U),         // SPMCSR = SPMEN
        enc_nop(), enc_nop(), enc_nop(), enc_nop(),
        enc_nop(), enc_nop(), enc_nop(), enc_nop(),
        enc_spm(),                  // timed out -> ignored
        enc_in(17, 0x37U),
        enc_nop(),
    };
    HexImage img = make_image(prog);
    auto interp = run_program(atmega328p, img, 40, false);
    auto jit = run_program(atmega328p, img, 40, true);

    assert_parity(interp, jit);
}

TEST_CASE("JIT parity P1-6: PUSH/POP route through jit_read_data/jit_write_data (GPR-mapped SP)") {
    // Point SP at 0x0015 (R21 in classic AVR data space) and verify PUSH/POP match interpreter.
    std::vector<u16> prog = {
        enc_ldi(16, 0x15U),
        enc_out(16, 0x3DU),         // SPL = 0x15
        enc_ldi(16, 0x00U),
        enc_out(16, 0x3EU),         // SPH = 0x00
        enc_ldi(17, 0x6CU),
        enc_push(17),               // writes R21 = 0x6C, SP -> 0x0014
        enc_pop(18),                // SP -> 0x0015, reads R21 -> r18 = 0x6C
        enc_nop(),
    };
    HexImage img = make_image(prog);
    auto interp = run_program(atmega328p, img, 40, false);
    auto jit = run_program(atmega328p, img, 40, true);

    assert_parity(interp, jit);
    CHECK(jit.gpr[21] == 0x6CU);
    CHECK(jit.gpr[18] == 0x6CU);
}

TEST_CASE("JIT parity P1-8: RJMP negative wrap-around from PC=0 wraps modulo flash_size") {
    // ATtiny13 has 512 flash words (0..511). RJMP -2 at PC=0 wraps to PC=511.
    std::vector<u16> prog(512, enc_nop());
    prog[0] = enc_rjmp(-2);         // 0 + 1 - 2 = -1 -> wraps to 511
    prog[511] = enc_ldi(16, 0x42U); // executes at 511, then PC=512 (halts)

    HexImage img = make_image(prog);
    auto interp = run_program(attiny13, img, 10, false);
    auto jit = run_program(attiny13, img, 10, true);

    assert_parity(interp, jit);
    CHECK(jit.gpr[16] == 0x42U);
}

TEST_CASE("JIT parity P0-3 & skip accounting: SBRC/SBRS/SBIS/SBIC over ALU, I/O, 2-word STS, and WDR") {
    // ATmega328P: GPIOR0 = io 0x1E (data 0x3E)
    std::vector<u16> prog = {
        enc_ldi(16, 0x05U),         // bits 0 and 2 set
        enc_out(16, 0x1EU),         // GPIOR0 = 0x05
        // 1. SBIS taken over 1-word OUT (must skip OUT, 2 cycles)
        enc_sbis(0x1EU, 0),
        enc_out(16, 0x05U),         // PORTB (skipped)
        // 2. SBIS not taken over 1-word LDI (1 cycle + 1 cycle)
        enc_sbis(0x1EU, 1),
        enc_ldi(17, 0x11U),         // executed
        // 3. SBIC taken over 2-word STS (3 cycles)
        enc_sbic(0x1EU, 1),
        enc_sts(17), 0x0100U,       // skipped 2-word
        // 4. SBRS taken over non-JIT WDR (ends block on pending skip, 2 cycles)
        enc_sbrs(16, 2),
        enc_wdr(),                  // skipped non-JIT
        // 5. SBRC not taken over ADD
        enc_sbrc(16, 0),
        enc_add(17, 16),            // r17 = 0x11 + 0x05 = 0x16
        enc_nop(),
    };
    HexImage img = make_image(prog);
    std::vector<u8> sram_interp, sram_jit;
    auto interp = run_program(atmega328p, img, 50, false, &sram_interp, 0x0100U, 1);
    auto jit = run_program(atmega328p, img, 50, true, &sram_jit, 0x0100U, 1);

    assert_parity(interp, jit);
    CHECK(jit.gpr[17] == 0x16U);
    CHECK(sram_jit[0] == 0x00U);
    CHECK(sram_jit[0] == sram_interp[0]);
}

TEST_CASE("JIT parity P1-7: inlined backward loop yields cleanly on mid-loop I=1 + pending IRQ") {
    std::vector<u16> prog(0x28, enc_nop());
    size_t pc = 0;
    prog[pc++] = enc_ldi(16, 0x01U);
    prog[pc++] = enc_sts(16); prog[pc++] = 0x006EU; // TIMSK0 = TOIE0
    prog[pc++] = enc_ldi(16, 0xF8U);
    prog[pc++] = enc_out(16, 0x26U);                // TCNT0 = 0xF8
    prog[pc++] = enc_ldi(16, 0x01U);
    prog[pc++] = enc_out(16, 0x25U);                // TCCR0B = /1
    prog[pc++] = enc_ldi(18, 12U);                  // loop counter
    prog[pc++] = enc_ldi(19, 0x80U);
    // Backward loop starts here (pc = 9):
    const size_t loop_pc = pc;
    prog[pc++] = enc_out(19, 0x3FU);                // OUT SREG, 0x80
    prog[pc++] = enc_subi(18, 1U);                  // r18--
    const int8_t disp = static_cast<int8_t>(static_cast<int>(loop_pc) - static_cast<int>(pc + 1));
    prog[pc++] = enc_brne(disp);                    // BRNE loop_pc
    prog[pc++] = enc_rjmp(-1);

    size_t isr = 0x20;
    prog[isr++] = enc_ldi(24, 0x99U);               // mark ISR ran
    prog[isr++] = enc_ldi(16, 0x00U);
    prog[isr++] = enc_out(16, 0x25U);               // stop Timer0
    prog[isr++] = enc_reti();

    HexImage img = make_image(prog);
    auto interp = run_program(atmega328p, img, 120, false);
    auto jit = run_program(atmega328p, img, 120, true);

    assert_parity(interp, jit);
    CHECK(jit.gpr[24] == 0x99U);
    CHECK(jit.gpr[18] == 0U);
}

#endif // VIOAVR_HAVE_JIT
