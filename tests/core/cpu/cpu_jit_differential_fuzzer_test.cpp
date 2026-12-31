#include <array>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <vector>

#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/device.hpp"
#include "vioavr/core/devices/atmega2560.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/devices/attiny13.hpp"
#include "vioavr/core/devices/attiny85.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/machine.hpp"

#ifndef VIOAVR_HAVE_JIT
int main() {
    std::cout << "SKIP: JIT not enabled in this build\n";
    return 0;
}
#else

namespace {

using namespace vioavr::core;
using namespace vioavr::core::devices;

struct SplitMix64 {
    uint64_t state;
    explicit SplitMix64(uint64_t seed) noexcept : state(seed) {}
    uint64_t next() noexcept {
        uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    uint32_t next_u32(uint32_t bound) noexcept {
        return bound == 0U ? 0U : static_cast<uint32_t>(next() % bound);
    }
};

// AVR instruction encoders
constexpr u16 enc_nop() { return 0x0000U; }
constexpr u16 enc_2reg(u16 base, u8 rd, u8 rr) {
    return static_cast<u16>(base | ((rd & 0x1FU) << 4U) | (rr & 0x0FU) | ((rr & 0x10U) << 5U));
}
constexpr u16 enc_imm(u16 base, u8 rd_hi, u8 k) {
    return static_cast<u16>(base | ((k & 0xF0U) << 4U) | (((rd_hi - 16U) & 0x0FU) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_1reg(u16 base, u8 rd) {
    return static_cast<u16>(base | ((rd & 0x1FU) << 4U));
}
constexpr u16 enc_ldi(u8 rd, u8 k) { return enc_imm(0xE000U, rd, k); }
constexpr u16 enc_subi(u8 rd, u8 k) { return enc_imm(0x5000U, rd, k); }
constexpr u16 enc_sbci(u8 rd, u8 k) { return enc_imm(0x4000U, rd, k); }
constexpr u16 enc_andi(u8 rd, u8 k) { return enc_imm(0x7000U, rd, k); }
constexpr u16 enc_ori(u8 rd, u8 k) { return enc_imm(0x6000U, rd, k); }
constexpr u16 enc_cpi(u8 rd, u8 k) { return enc_imm(0x3000U, rd, k); }
constexpr u16 enc_movw(u8 rd_even, u8 rr_even) {
    return static_cast<u16>(0x0100U | (((rd_even >> 1U) & 0x0FU) << 4U) | ((rr_even >> 1U) & 0x0FU));
}
constexpr u16 enc_muls(u8 rd_hi, u8 rr_hi) {
    return static_cast<u16>(0x0200U | (((rd_hi - 16U) & 0x0FU) << 4U) | ((rr_hi - 16U) & 0x0FU));
}
constexpr u16 enc_mulsu_family(u16 base, u8 rd_16_23, u8 rr_16_23) {
    return static_cast<u16>(base | (((rd_16_23 - 16U) & 0x07U) << 4U) | ((rr_16_23 - 16U) & 0x07U));
}
constexpr u16 enc_adiw(u8 pair, u8 k) {
    return static_cast<u16>(0x9600U | ((k & 0x30U) << 2U) | ((pair & 0x03U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_sbiw(u8 pair, u8 k) {
    return static_cast<u16>(0x9700U | ((k & 0x30U) << 2U) | ((pair & 0x03U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_in(u8 rd, u8 io) {
    return static_cast<u16>(0xB000U | ((rd & 0x1FU) << 4U) | ((io & 0x30U) << 5U) | (io & 0x0FU));
}
constexpr u16 enc_out(u8 rr, u8 io) {
    return static_cast<u16>(0xB800U | ((rr & 0x1FU) << 4U) | ((io & 0x30U) << 5U) | (io & 0x0FU));
}
constexpr u16 enc_sbi(u8 io, u8 bit) { return static_cast<u16>(0x9A00U | ((io & 0x1FU) << 3U) | (bit & 0x07U)); }
constexpr u16 enc_cbi(u8 io, u8 bit) { return static_cast<u16>(0x9800U | ((io & 0x1FU) << 3U) | (bit & 0x07U)); }
constexpr u16 enc_sbic(u8 io, u8 bit) { return static_cast<u16>(0x9900U | ((io & 0x1FU) << 3U) | (bit & 0x07U)); }
constexpr u16 enc_sbis(u8 io, u8 bit) { return static_cast<u16>(0x9B00U | ((io & 0x1FU) << 3U) | (bit & 0x07U)); }
constexpr u16 enc_sbrc(u8 rr, u8 bit) { return static_cast<u16>(0xFC00U | ((rr & 0x1FU) << 4U) | (bit & 0x07U)); }
constexpr u16 enc_sbrs(u8 rr, u8 bit) { return static_cast<u16>(0xFE00U | ((rr & 0x1FU) << 4U) | (bit & 0x07U)); }
constexpr u16 enc_bst(u8 rd, u8 bit) { return static_cast<u16>(0xFA00U | ((rd & 0x1FU) << 4U) | (bit & 0x07U)); }
constexpr u16 enc_bld(u8 rd, u8 bit) { return static_cast<u16>(0xF800U | ((rd & 0x1FU) << 4U) | (bit & 0x07U)); }
constexpr u16 enc_bset(u8 s) { return static_cast<u16>(0x9408U | ((s & 0x07U) << 4U)); }
constexpr u16 enc_bclr(u8 s) { return static_cast<u16>(0x9488U | ((s & 0x07U) << 4U)); }
constexpr u16 enc_ldd_z(u8 rd, u8 q) {
    return static_cast<u16>(0x8000U | ((q & 0x20U) << 8U) | ((q & 0x18U) << 7U) | ((rd & 0x1FU) << 4U) | (q & 0x07U));
}
constexpr u16 enc_std_z(u8 rr, u8 q) {
    return static_cast<u16>(0x8200U | ((q & 0x20U) << 8U) | ((q & 0x18U) << 7U) | ((rr & 0x1FU) << 4U) | (q & 0x07U));
}
constexpr u16 enc_ldd_y(u8 rd, u8 q) {
    return static_cast<u16>(0x8008U | ((q & 0x20U) << 8U) | ((q & 0x18U) << 7U) | ((rd & 0x1FU) << 4U) | (q & 0x07U));
}
constexpr u16 enc_std_y(u8 rr, u8 q) {
    return static_cast<u16>(0x8208U | ((q & 0x20U) << 8U) | ((q & 0x18U) << 7U) | ((rr & 0x1FU) << 4U) | (q & 0x07U));
}
constexpr u16 enc_lds(u8 rd) { return static_cast<u16>(0x9000U | ((rd & 0x1FU) << 4U)); }
constexpr u16 enc_sts(u8 rr) { return static_cast<u16>(0x9200U | ((rr & 0x1FU) << 4U)); }
constexpr u16 enc_push(u8 rr) { return static_cast<u16>(0x920FU | ((rr & 0x1FU) << 4U)); }
constexpr u16 enc_pop(u8 rd) { return static_cast<u16>(0x900FU | ((rd & 0x1FU) << 4U)); }
constexpr u16 enc_rjmp(int16_t disp) { return static_cast<u16>(0xC000U | (static_cast<u16>(disp) & 0x0FFFU)); }
constexpr u16 enc_rcall(int16_t disp) { return static_cast<u16>(0xD000U | (static_cast<u16>(disp) & 0x0FFFU)); }
constexpr u16 enc_brbs(u8 bit, int8_t disp) {
    return static_cast<u16>(0xF000U | ((static_cast<u16>(disp) & 0x7FU) << 3U) | (bit & 0x07U));
}
constexpr u16 enc_brbc(u8 bit, int8_t disp) {
    return static_cast<u16>(0xF400U | ((static_cast<u16>(disp) & 0x7FU) << 3U) | (bit & 0x07U));
}
constexpr u16 enc_brne(int8_t disp) { return enc_brbc(1U, disp); }
constexpr u16 enc_ret() { return 0x9508U; }
constexpr u16 enc_reti() { return 0x9518U; }

struct DiffState {
    std::array<u8, 32> gpr{};
    u8 sreg{};
    u16 sp{};
    u32 pc{};
    u64 cycles{};
    u64 instructions{};
    u64 jit_execs{};
    std::vector<u8> sram;
};

DiffState run_one(const DeviceDescriptor& dev,
                  const std::vector<u16>& program,
                  const std::array<u8, 32>& init_gpr,
                  u8 init_sreg,
                  u64 cycle_budget,
                  bool jit_enabled,
                  size_t sram_probe_len) {
    Machine m(dev);
    m.cpu().enable_jit(jit_enabled);
    m.bus().load_image(HexImage{.flash_words = program, .entry_word = 0U});
    m.reset();
    for (u8 r = 0; r < 32U; ++r) {
        m.cpu().write_register(r, init_gpr[r]);
    }
    m.cpu().write_sreg(init_sreg);
    m.run(cycle_budget);

    const auto cs = m.cpu().snapshot();
    DiffState st;
    st.gpr = cs.gpr;
    st.sreg = cs.sreg;
    st.sp = cs.stack_pointer;
    st.pc = cs.program_counter;
    st.cycles = cs.cycles;
    st.instructions = cs.instructions_executed;
    st.jit_execs = m.cpu().jit_debug_stats().execute_count;
    st.sram.resize(sram_probe_len);
    const u16 sram_base = dev.sram_range().begin;
    for (size_t i = 0; i < sram_probe_len; ++i) {
        st.sram[i] = m.bus().read_data(static_cast<u16>(sram_base + i));
    }
    return st;
}

bool compare_states(const char* label, uint32_t case_id, const std::vector<u16>& prog,
                    const DiffState& interp, const DiffState& jit, bool require_jit_exec) {
    bool ok = true;
    if (require_jit_exec && jit.jit_execs == 0U) {
        std::cerr << "[FAIL] " << label << " #" << case_id << ": JIT never executed (jit_execs=0)\n";
        return false;
    }
    if (interp.gpr != jit.gpr) {
        ok = false;
        std::cerr << "[DIFF] " << label << " #" << case_id << " GPR mismatch:";
        for (int r = 0; r < 32; ++r) {
            if (interp.gpr[r] != jit.gpr[r]) {
                std::cerr << " r" << r << "(I=0x" << std::hex << int(interp.gpr[r])
                          << ",J=0x" << int(jit.gpr[r]) << ")" << std::dec;
            }
        }
        std::cerr << "\n";
    }
    if (interp.sreg != jit.sreg) {
        ok = false;
        std::cerr << "[DIFF] " << label << " #" << case_id << " SREG mismatch: I=0x"
                  << std::hex << int(interp.sreg) << " J=0x" << int(jit.sreg) << std::dec << "\n";
    }
    if (interp.sp != jit.sp) {
        ok = false;
        std::cerr << "[DIFF] " << label << " #" << case_id << " SP mismatch: I=0x"
                  << std::hex << interp.sp << " J=0x" << jit.sp << std::dec << "\n";
    }
    if (interp.pc != jit.pc) {
        ok = false;
        std::cerr << "[DIFF] " << label << " #" << case_id << " PC mismatch: I=0x"
                  << std::hex << interp.pc << " J=0x" << jit.pc << std::dec << "\n";
    }
    if (interp.cycles != jit.cycles) {
        ok = false;
        std::cerr << "[DIFF] " << label << " #" << case_id << " cycles mismatch: I="
                  << interp.cycles << " J=" << jit.cycles << "\n";
    }
    if (interp.instructions != jit.instructions) {
        ok = false;
        std::cerr << "[DIFF] " << label << " #" << case_id << " instructions mismatch: I="
                  << interp.instructions << " J=" << jit.instructions << "\n";
    }
    if (interp.sram != jit.sram) {
        ok = false;
        for (size_t i = 0; i < interp.sram.size(); ++i) {
            if (interp.sram[i] != jit.sram[i]) {
                std::cerr << "[DIFF] " << label << " #" << case_id << " SRAM[+" << i << "] mismatch: I=0x"
                          << std::hex << int(interp.sram[i]) << " J=0x" << int(jit.sram[i]) << std::dec << "\n";
                break;
            }
        }
    }
    if (!ok) {
        std::cerr << "  Program words (" << prog.size() << "):";
        for (size_t i = 0; i < prog.size() && i < 32; ++i) {
            std::cerr << " 0x" << std::hex << std::setw(4) << std::setfill('0') << prog[i];
        }
        std::cerr << std::dec << "\n";
    }
    return ok;
}

// Generate a randomized hot-loop program exercising diverse AVR instruction classes
std::vector<u16> generate_fuzz_program(SplitMix64& rng, const DeviceDescriptor& dev, bool allow_mul) {
    std::vector<u16> p;
    const u16 sram_base = dev.sram_range().begin;

    // Reserve r23 as loop counter (12 iterations so JIT compiles and executes hot loop)
    // Reserve r26..r31 (X, Y, Z) initialized safely to sram_base + 16
    p.push_back(enc_ldi(23, 12));
    const u16 safe_ptr = static_cast<u16>(sram_base + 16U);
    p.push_back(enc_ldi(26, static_cast<u8>(safe_ptr & 0xFFU)));
    p.push_back(enc_ldi(27, static_cast<u8>((safe_ptr >> 8U) & 0xFFU)));
    p.push_back(enc_ldi(28, static_cast<u8>(safe_ptr & 0xFFU)));
    p.push_back(enc_ldi(29, static_cast<u8>((safe_ptr >> 8U) & 0xFFU)));
    p.push_back(enc_ldi(30, static_cast<u8>(safe_ptr & 0xFFU)));
    p.push_back(enc_ldi(31, static_cast<u8>((safe_ptr >> 8U) & 0xFFU)));

    const size_t loop_start = p.size();
    const uint32_t body_len = 8U + rng.next_u32(14U);

    // Helper: pick a scratch GPR in r0..r22 (never clobber loop counter r23, r24..r25 helpers, or X/Y/Z pointers r26..r31)
    auto rand_reg = [&]() -> u8 { return static_cast<u8>(rng.next_u32(23U)); };
    auto rand_hi = [&]() -> u8 { return static_cast<u8>(16U + rng.next_u32(7U)); }; // r16..r22
    auto rand_even = [&]() -> u8 { return static_cast<u8>(rng.next_u32(11U) * 2U); }; // r0..r20 even

    int push_balance = 0;

    for (uint32_t i = 0; i < body_len; ++i) {
        const uint32_t cls = rng.next_u32(22U);
        switch (cls) {
            case 0: p.push_back(enc_2reg(0x0C00U, rand_reg(), rand_reg())); break; // ADD
            case 1: p.push_back(enc_2reg(0x1C00U, rand_reg(), rand_reg())); break; // ADC
            case 2: p.push_back(enc_2reg(0x1800U, rand_reg(), rand_reg())); break; // SUB
            case 3: p.push_back(enc_2reg(0x0800U, rand_reg(), rand_reg())); break; // SBC
            case 4: p.push_back(enc_2reg(0x2000U, rand_reg(), rand_reg())); break; // AND
            case 5: p.push_back(enc_2reg(0x2800U, rand_reg(), rand_reg())); break; // OR
            case 6: p.push_back(enc_2reg(0x2400U, rand_reg(), rand_reg())); break; // EOR
            case 7: p.push_back(enc_2reg(0x1400U, rand_reg(), rand_reg())); break; // CP
            case 8: p.push_back(enc_2reg(0x0400U, rand_reg(), rand_reg())); break; // CPC
            case 9: p.push_back(enc_2reg(0x2C00U, rand_reg(), rand_reg())); break; // MOV
            case 10: p.push_back(enc_movw(rand_even(), rand_even())); break;       // MOVW
            case 11: { // Immediates
                const u8 rd = rand_hi();
                const u8 k = static_cast<u8>(rng.next());
                switch (rng.next_u32(6U)) {
                    case 0: p.push_back(enc_ldi(rd, k)); break;
                    case 1: p.push_back(enc_subi(rd, k)); break;
                    case 2: p.push_back(enc_sbci(rd, k)); break;
                    case 3: p.push_back(enc_andi(rd, k)); break;
                    case 4: p.push_back(enc_ori(rd, k)); break;
                    default: p.push_back(enc_cpi(rd, k)); break;
                }
                break;
            }
            case 12: { // 1-reg ALU ops
                const u8 rd = rand_reg();
                static constexpr u16 kOps[] = {0x9400U, 0x9401U, 0x9402U, 0x9403U, 0x9405U, 0x9406U, 0x9407U, 0x940AU};
                // COM, NEG, SWAP, INC, ASR, LSR, ROR, DEC
                p.push_back(enc_1reg(kOps[rng.next_u32(8U)], rd));
                break;
            }
            case 13: { // ADIW / SBIW on r25:r24 + BST/BLD/BSET/BCLR
                const u8 bit = static_cast<u8>(rng.next_u32(7U)); // bits 0..6 (not I-bit)
                const u8 k6 = static_cast<u8>(rng.next_u32(64U));
                switch (rng.next_u32(6U)) {
                    case 0: p.push_back(enc_adiw(0U, k6)); break;
                    case 1: p.push_back(enc_sbiw(0U, k6)); break;
                    case 2: p.push_back(enc_bst(rand_reg(), static_cast<u8>(rng.next_u32(8U)))); break;
                    case 3: p.push_back(enc_bld(rand_reg(), static_cast<u8>(rng.next_u32(8U)))); break;
                    case 4: p.push_back(enc_bset(bit)); break;
                    default: p.push_back(enc_bclr(bit)); break;
                }
                break;
            }
            case 14: { // Multiply family (if supported by device)
                if (allow_mul) {
                    switch (rng.next_u32(6U)) {
                        case 0: p.push_back(enc_2reg(0x9C00U, rand_reg(), rand_reg())); break; // MUL
                        case 1: p.push_back(enc_muls(rand_hi(), rand_hi())); break;            // MULS
                        case 2: p.push_back(enc_mulsu_family(0x0300U, rand_hi(), rand_hi())); break; // MULSU
                        case 3: p.push_back(enc_mulsu_family(0x0308U, rand_hi(), rand_hi())); break; // FMUL
                        case 4: p.push_back(enc_mulsu_family(0x0380U, rand_hi(), rand_hi())); break; // FMULS
                        default: p.push_back(enc_mulsu_family(0x0388U, rand_hi(), rand_hi())); break; // FMULSU
                    }
                } else {
                    p.push_back(enc_2reg(0x0C00U, rand_reg(), rand_reg()));
                }
                break;
            }
            case 15: { // LDD/STD, balanced LD/ST post-inc/pre-dec on X/Y/Z, and LPM
                const u8 q = static_cast<u8>(rng.next_u32(32U));
                const u8 r = rand_reg();
                switch (rng.next_u32(7U)) {
                    case 0: p.push_back(enc_ldd_z(r, q)); break;
                    case 1: p.push_back(enc_std_z(r, q)); break;
                    case 2: p.push_back(enc_ldd_y(r, q)); break;
                    case 3: p.push_back(enc_std_y(r, q)); break;
                    case 4: // ST X+, r; LD r, -X (net pointer delta = 0)
                        p.push_back(enc_1reg(0x920DU, r));
                        p.push_back(enc_1reg(0x900EU, rand_reg()));
                        break;
                    case 5: // ST Y+, r; LD r, -Y (net pointer delta = 0)
                        p.push_back(enc_1reg(0x9209U, r));
                        p.push_back(enc_1reg(0x900AU, rand_reg()));
                        break;
                    default: // LPM Rd, Z (0x9004)
                        p.push_back(enc_1reg(0x9004U, r));
                        break;
                }
                break;
            }
            case 16: { // LDS / STS to SRAM (2-word instructions!)
                const u16 addr = static_cast<u16>(sram_base + rng.next_u32(48U));
                if (rng.next_u32(2U) == 0U) {
                    p.push_back(enc_lds(rand_reg()));
                } else {
                    p.push_back(enc_sts(rand_reg()));
                }
                p.push_back(addr);
                break;
            }
            case 17: { // Balanced PUSH / POP
                if (push_balance < 4 && rng.next_u32(2U) == 0U) {
                    p.push_back(enc_push(rand_reg()));
                    ++push_balance;
                } else if (push_balance > 0) {
                    p.push_back(enc_pop(rand_reg()));
                    --push_balance;
                } else {
                    p.push_back(enc_push(rand_reg()));
                    p.push_back(enc_pop(rand_reg()));
                }
                break;
            }
            case 18: { // Skip instructions (CPSE / SBRC / SBRS) over 1-word OR 2-word instruction!
                const uint32_t kind = rng.next_u32(3U);
                if (kind == 0U) {
                    p.push_back(enc_2reg(0x1000U, rand_reg(), rand_reg())); // CPSE
                } else if (kind == 1U) {
                    p.push_back(enc_sbrc(rand_reg(), static_cast<u8>(rng.next_u32(8U))));
                } else {
                    p.push_back(enc_sbrs(rand_reg(), static_cast<u8>(rng.next_u32(8U))));
                }
                if (rng.next_u32(2U) == 0U) {
                    // 1-word target
                    p.push_back(enc_2reg(0x0C00U, rand_reg(), rand_reg()));
                } else {
                    // 2-word target (LDS)
                    p.push_back(enc_lds(rand_reg()));
                    p.push_back(static_cast<u16>(sram_base + rng.next_u32(32U)));
                }
                break;
            }
            case 19: { // Forward short branch (BRBS / BRBC skipping 1 or 2 words)
                const u8 bit = static_cast<u8>(rng.next_u32(7U));
                const int8_t disp = static_cast<int8_t>(1 + rng.next_u32(2U));
                p.push_back((rng.next_u32(2U) == 0U) ? enc_brbs(bit, disp) : enc_brbc(bit, disp));
                p.push_back(enc_2reg(0x2400U, rand_reg(), rand_reg()));
                if (disp == 2) {
                    p.push_back(enc_2reg(0x0C00U, rand_reg(), rand_reg()));
                }
                break;
            }
            case 20: { // Safe I/O ops on PORTB/DDRB (classic ATmega328P IO 0x04/0x05; ATtiny85 0x17/0x18)
                const u8 io_addr = (dev.ports[0].port_address >= 0x20U)
                    ? static_cast<u8>(dev.ports[0].port_address - 0x20U) : 0x05U;
                if (io_addr < 0x20U) {
                    switch (rng.next_u32(6U)) {
                        case 0: p.push_back(enc_out(rand_reg(), io_addr)); break;
                        case 1: p.push_back(enc_in(rand_reg(), io_addr)); break;
                        case 2: p.push_back(enc_sbi(io_addr, static_cast<u8>(rng.next_u32(8U)))); break;
                        case 3: p.push_back(enc_cbi(io_addr, static_cast<u8>(rng.next_u32(8U)))); break;
                        case 4:
                            p.push_back(enc_sbic(io_addr, static_cast<u8>(rng.next_u32(8U))));
                            p.push_back(enc_2reg(0x0C00U, rand_reg(), rand_reg()));
                            break;
                        default:
                            p.push_back(enc_sbis(io_addr, static_cast<u8>(rng.next_u32(8U))));
                            p.push_back(enc_lds(rand_reg()));
                            p.push_back(static_cast<u16>(sram_base + rng.next_u32(32U)));
                            break;
                    }
                } else {
                    p.push_back(enc_nop());
                }
                break;
            }
            default: { // Small inline RCALL subroutine (jump over sub, then call it)
                // RJMP +2; ADD r2, r3; RET; RCALL -3
                p.push_back(enc_rjmp(2));
                p.push_back(enc_2reg(0x0C00U, rand_reg(), rand_reg()));
                p.push_back(enc_ret());
                p.push_back(enc_rcall(-3));
                break;
            }
        }
    }

    // Drain any unbalanced pushes before loop latch
    while (push_balance > 0) {
        p.push_back(enc_pop(rand_reg()));
        --push_balance;
    }

    // Loop footer: SUBI r23, 1; BRNE loop_start; RJMP -1 (halt spin)
    p.push_back(enc_subi(23, 1));
    const int disp = static_cast<int>(loop_start) - static_cast<int>(p.size()) - 1;
    if (disp >= -64 && disp <= 63) {
        p.push_back(enc_brne(static_cast<int8_t>(disp)));
    } else {
        // Fallback: BRNE +1; RJMP +1; RJMP loop_start
        p.push_back(enc_brbc(1U, 1));
        p.push_back(enc_rjmp(1));
        const int rj_disp = static_cast<int>(loop_start) - static_cast<int>(p.size()) - 1;
        p.push_back(enc_rjmp(static_cast<int16_t>(rj_disp)));
    }
    p.push_back(enc_rjmp(-1));
    return p;
}

bool test_timer_interrupt_jit_parity() {
    // ATmega328P: Timer0 overflow ISR at vector 16 (word 0x20).
    // Main loop increments r20, writes to SRAM, and runs 1000+ cycles while Timer0 overflows repeatedly.
    std::vector<u16> p(0x40U, enc_nop());
    // Reset vector (word 0): RJMP 0x28
    p[0] = enc_rjmp(0x27);
    // Vector 16 (Timer0 OVF, word 0x20):
    //   PUSH r16; IN r16, SREG (0x3F); PUSH r16; INC r21; POP r16; OUT SREG, r16; POP r16; RETI
    p[0x20] = enc_push(16);
    p[0x21] = enc_in(16, 0x3F);
    p[0x22] = enc_push(16);
    p[0x23] = enc_1reg(0x9403U, 21); // INC r21
    p[0x24] = enc_pop(16);
    p[0x25] = enc_out(16, 0x3F);
    p[0x26] = enc_pop(16);
    p[0x27] = enc_reti();

    // Main program at word 0x28:
    //   LDI r16, 0x01; STS TIMSK0 (0x6E), r16
    //   LDI r16, 0x01; OUT TCCR0B (0x25), r16  (prescaler /1 -> OVF every 256 cycles!)
    //   BSET 7 (SEI)
    //   LDI r17, 100
    // loop:
    //   ADD r20, r17; EOR r22, r20; SUBI r17, 1; BRNE loop
    //   RJMP -1
    size_t idx = 0x28;
    p[idx++] = enc_ldi(16, 0x01);
    p[idx++] = enc_sts(16);
    p[idx++] = 0x006EU; // TIMSK0
    p[idx++] = enc_ldi(16, 0x01);
    p[idx++] = enc_out(16, 0x25); // TCCR0B (data 0x45 -> IO 0x25)
    p[idx++] = enc_bset(7); // SEI
    p[idx++] = enc_ldi(17, 100);
    const size_t loop_w = idx;
    p[idx++] = enc_2reg(0x0C00U, 20, 17); // ADD r20, r17
    p[idx++] = enc_2reg(0x2400U, 22, 20); // EOR r22, r20
    p[idx++] = enc_subi(17, 1);
    p[idx++] = enc_brne(static_cast<int8_t>(static_cast<int>(loop_w) - static_cast<int>(idx) - 1));
    p[idx++] = enc_rjmp(-1);

    std::array<u8, 32> init_gpr{};
    const auto interp = run_one(atmega328p, p, init_gpr, 0U, 2500U, false, 64U);
    const auto jit = run_one(atmega328p, p, init_gpr, 0U, 2500U, true, 64U);
    if (interp.gpr[21] < 5U) {
        std::cerr << "[FAIL] Timer0 ISR did not fire enough times: r21=" << int(interp.gpr[21]) << "\n";
        return false;
    }
    return compare_states("Timer0_ISR_Preempt", 0U, p, interp, jit, true);
}

} // namespace

int main() {
    uint32_t cases_per_device = 200U;
    if (const char* env = std::getenv("VIOAVR_JIT_FUZZ_CASES")) {
        const long parsed = std::strtol(env, nullptr, 10);
        if (parsed > 0 && parsed <= 100000L) {
            cases_per_device = static_cast<uint32_t>(parsed);
        }
    }

    struct Target {
        const char* name;
        const DeviceDescriptor* dev;
        bool allow_mul;
        size_t sram_probe;
    };
    const Target targets[] = {
        {"ATmega328P", &atmega328p, true, 64U},
        {"ATmega2560", &atmega2560, true, 64U}, // 22-bit PC (3-byte stack push/pop)
        {"ATtiny85",   &attiny85,   false, 64U},
        {"ATtiny13",   &attiny13,   false, 48U}, // 8-bit SP
    };

    SplitMix64 rng(0x4A49544449464633ULL); // "JITDIFF3"
    uint32_t total_cases = 0;

    for (const auto& t : targets) {
        for (uint32_t c = 0; c < cases_per_device; ++c) {
            std::array<u8, 32> init_gpr{};
            for (u8 r = 0; r < 32U; ++r) {
                init_gpr[r] = static_cast<u8>(rng.next());
            }
            const u8 init_sreg = static_cast<u8>(rng.next() & 0x7FU); // keep I=0 for pure block fuzz
            const auto prog = generate_fuzz_program(rng, *t.dev, t.allow_mul);

            const auto interp = run_one(*t.dev, prog, init_gpr, init_sreg, 1500U, false, t.sram_probe);
            const auto jit = run_one(*t.dev, prog, init_gpr, init_sreg, 1500U, true, t.sram_probe);
            if (!compare_states(t.name, c, prog, interp, jit, true)) {
                return 1;
            }
            ++total_cases;
        }
    }

    if (!test_timer_interrupt_jit_parity()) {
        return 1;
    }
    ++total_cases;

    std::cout << "PASS: Interpreter-vs-JIT differential fuzzer passed " << total_cases
              << " randomized & ISR-preempted programs across 4 AVR architectures with 0 divergences.\n";
    return 0;
}
#endif
