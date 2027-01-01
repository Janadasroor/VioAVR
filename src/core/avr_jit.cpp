#include "vioavr/core/avr_jit.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/types.hpp"
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace vioavr::core::jit {

// ---------------------------------------------------------------------------
// C++ flag helpers called from JIT-compiled code
// These must be 'extern "C"' so their addresses are stable for embedding
// in JIT code (no name mangling issues).
// ---------------------------------------------------------------------------
extern "C" {

void jit_add_flags(JitState* state, uint8_t rd, uint8_t rr, uint8_t result) {
    bool d7 = (rd & 0x80) != 0;
    bool s7 = (rr & 0x80) != 0;
    bool r7 = (result & 0x80) != 0;
    bool d3 = (rd & 0x08) != 0;
    bool s3 = (rr & 0x08) != 0;
    bool r3 = (result & 0x08) != 0;
    bool c = (d7 && s7) || (s7 && !r7) || (!r7 && d7);
    bool z = (result == 0);
    bool n = r7;
    bool v = (d7 && s7 && !r7) || (!d7 && !s7 && r7);
    bool h = (d3 && s3) || (s3 && !r3) || (!r3 && d3);
    bool s = n ^ v;
    state->sreg = (state->sreg & 0xC0) | sreg_to_byte(c, z, n, v, s, h, false, false);
}

void jit_sub_flags(JitState* state, uint8_t rd, uint8_t rr, uint8_t result) {
    bool d7 = (rd & 0x80) != 0;
    bool s7 = (rr & 0x80) != 0;
    bool r7 = (result & 0x80) != 0;
    bool d3 = (rd & 0x08) != 0;
    bool s3 = (rr & 0x08) != 0;
    bool r3 = (result & 0x08) != 0;
    bool c = (!d7 && s7) || (s7 && r7) || (r7 && !d7);
    bool z = (result == 0);
    bool n = r7;
    bool v = (d7 && !s7 && !r7) || (!d7 && s7 && r7);
    bool h = (!d3 && s3) || (s3 && r3) || (r3 && !d3);
    bool s = n ^ v;
    state->sreg = (state->sreg & 0xC0) | sreg_to_byte(c, z, n, v, s, h, false, false);
}

void jit_logic_flags(JitState* state, uint8_t /*rd*/, uint8_t /*rr*/, uint8_t result) {
    bool z = (result == 0);
    bool n = (result & 0x80) != 0;
    bool v = false;
    bool s = n ^ v;
    state->sreg = (state->sreg & 0xE1) | sreg_to_byte(false, z, n, v, s, false, false, false);
}

// Sync pending block cycles to peripherals (call before I/O reads and writes)
void jit_io_tick(JitState* state) {
    uint64_t block = state->jit_block_cycles;
    uint64_t synced = state->jit_synced_cycles;
    if (block > synced) {
        uint64_t delta = block - synced;
        state->bus->tick_peripherals(delta, 0xFF);
        state->cycles += delta;
        if (state->cpu_cycles_ptr != nullptr) {
            *state->cpu_cycles_ptr = state->cycles;
        }
        state->jit_synced_cycles = block;
        if (((state->sreg & 0x80U) != 0U && state->bus->interrupts_dirty()) ||
            (state->reset_triggered_ptr != nullptr && *state->reset_triggered_ptr)) {
            state->cycle_budget_limit = 0;
        }
    }
}

// Block end: sync remaining cycles, add instruction count, reset accumulators
void jit_block_end_tick(JitState* state, uint32_t insn_count) {
    jit_io_tick(state);
    state->instructions_executed += insn_count;
    state->jit_block_cycles = 0;
    state->jit_synced_cycles = 0;
}

// Memory access helpers for JIT-compiled LDD/STD/LDS/STS/IN/OUT/PUSH/POP/RCALL/RET/RETI
uint8_t jit_read_data(JitState* state, uint16_t addr) {
    auto& dev = state->bus->device();
    // Check classic AVR GPR data-space mapping FIRST so sph_address == 0 never aliases R0.
    if (dev.io_range.begin != 0U) {
        auto reg_range = dev.register_file_range;
        if (addr >= reg_range.begin && addr <= reg_range.end) {
            return state->gpr[addr - reg_range.begin];
        }
    }
    if (dev.sreg_address != 0U && addr == dev.sreg_address) {
        return state->sreg;
    }
    if (dev.spl_address != 0U && addr == dev.spl_address) {
        return static_cast<uint8_t>(state->sp & 0xFF);
    }
    if (dev.sph_address != 0U && addr == dev.sph_address) {
        return static_cast<uint8_t>((state->sp >> 8) & 0xFF);
    }
    auto sram = dev.sram_range();
    if (addr >= sram.begin && addr <= sram.end) {
        return state->bus->data_space()[addr];
    }
    const uint8_t ws = state->bus->get_wait_states(addr);
    if (ws > 0U) {
        state->jit_block_cycles += ws;
    }
    jit_io_tick(state);  // sync peripherals before reading
    return state->bus->read_data(addr);
}

void jit_write_data(JitState* state, uint16_t addr, uint8_t value) {
    auto& dev = state->bus->device();
    // Check classic AVR GPR data-space mapping FIRST so sph_address == 0 never aliases R0.
    if (dev.io_range.begin != 0U) {
        auto reg_range = dev.register_file_range;
        if (addr >= reg_range.begin && addr <= reg_range.end) {
            const u8 reg_idx = static_cast<u8>(addr - reg_range.begin);
            if (!(dev.is_avr8l && reg_idx < 16U)) {
                state->gpr[reg_idx] = value;
            }
            return;
        }
    }
    if (dev.sreg_address != 0U && addr == dev.sreg_address) {
        bool old_i = (state->sreg & 0x80) != 0;
        bool new_i = (value & 0x80) != 0;
        state->sreg = value;
        if (new_i && !old_i) {
            state->interrupt_delay = 1;
            state->cycle_budget_limit = 0;
        }
        return;
    }
    if (dev.spl_address != 0U && addr == dev.spl_address) {
        state->sp = (state->sp & 0xFF00) | value;
        state->bus->write_data(addr, value);
        return;
    }
    if (dev.sph_address != 0U && addr == dev.sph_address) {
        state->sp = (state->sp & 0x00FF) | (static_cast<uint16_t>(value) << 8);
        state->bus->write_data(addr, value);
        return;
    }
    auto sram = dev.sram_range();
    if (addr >= sram.begin && addr <= sram.end) {
        state->bus->data_space()[addr] = value;
        return;
    }
    const uint8_t ws = state->bus->get_wait_states(addr);
    if (ws > 0U) {
        state->jit_block_cycles += ws;
    }
    jit_io_tick(state);  // sync peripherals and live CPU cycles before writing
    if (dev.spmcsr_address != 0U && addr == dev.spmcsr_address) {
        if ((value & 0x01U) != 0U) {
            state->spm_lock_timeout = 4U;
            state->cycle_budget_limit = 0;
        }
    }
    state->bus->write_data(addr, value);
    if ((state->reset_triggered_ptr != nullptr && *state->reset_triggered_ptr) ||
        state->bus->should_stall_cpu(state->pc) ||
        ((state->sreg & 0x80U) != 0U && state->bus->interrupts_dirty())) {
        state->cycle_budget_limit = 0;
    }
}

void jit_push(JitState* state, uint8_t value) {
    jit_write_data(state, state->sp, value);
    state->sp--;
}

uint8_t jit_pop(JitState* state) {
    state->sp++;
    return jit_read_data(state, state->sp);
}

// Shift helpers
void jit_lsr(JitState* state, uint8_t rd) {
    uint8_t val = state->gpr[rd];
    uint8_t old_bit0 = val & 1;
    state->gpr[rd] = val >> 1;
    uint8_t r = state->gpr[rd];
    uint8_t c = old_bit0;
    uint8_t n = (r & 0x80) ? 1 : 0;
    uint8_t z = (r == 0) ? 1 : 0;
    uint8_t v = n ^ c;
    uint8_t s = n ^ v;
    state->sreg = (state->sreg & 0xE0) | c | (z << 1) | (n << 2) | (v << 3) | (s << 4);
}

void jit_asr(JitState* state, uint8_t rd) {
    int8_t val = static_cast<int8_t>(state->gpr[rd]);
    uint8_t old_bit0 = static_cast<uint8_t>(val) & 1;
    state->gpr[rd] = static_cast<uint8_t>(val >> 1);
    uint8_t r = state->gpr[rd];
    uint8_t c = old_bit0;
    uint8_t n = (r & 0x80) ? 1 : 0;
    uint8_t z = (r == 0) ? 1 : 0;
    uint8_t v = n ^ c;
    uint8_t s = n ^ v;
    state->sreg = (state->sreg & 0xE0) | c | (z << 1) | (n << 2) | (v << 3) | (s << 4);
}

void jit_ror(JitState* state, uint8_t rd) {
    uint8_t val = state->gpr[rd];
    uint8_t old_c = state->sreg & 1;
    uint8_t old_bit0 = val & 1;
    state->gpr[rd] = static_cast<uint8_t>((val >> 1) | (old_c << 7));
    uint8_t r = state->gpr[rd];
    uint8_t c = old_bit0;
    uint8_t n = (r & 0x80) ? 1 : 0;
    uint8_t z = (r == 0) ? 1 : 0;
    uint8_t v = n ^ c;
    uint8_t s = n ^ v;
    state->sreg = (state->sreg & 0xE0) | c | (z << 1) | (n << 2) | (v << 3) | (s << 4);
}

void jit_sbci(JitState* state, uint8_t rd, uint8_t imm) {
    uint8_t old_sreg = state->sreg;
    uint8_t carry = old_sreg & 1;
    uint8_t lhs = state->gpr[rd];
    uint8_t result = static_cast<uint8_t>(lhs - imm - carry);
    state->gpr[rd] = result;

    bool d7 = (lhs & 0x80) != 0;
    bool s7 = (imm & 0x80) != 0;
    bool r7 = (result & 0x80) != 0;
    bool d3 = (lhs & 0x08) != 0;
    bool s3 = (imm & 0x08) != 0;
    bool r3 = (result & 0x08) != 0;
    bool c = (!d7 && s7) || (s7 && r7) || (r7 && !d7);
    bool z = ((old_sreg & 2) != 0) && (result == 0);
    bool n = r7;
    bool v = (d7 && !s7 && !r7) || (!d7 && s7 && r7);
    bool h = (!d3 && s3) || (s3 && r3) || (r3 && !d3);
    bool s = n ^ v;
    state->sreg = (state->sreg & 0xC0) | sreg_to_byte(c, z, n, v, s, h, false, false);
}

void jit_adc(JitState* state, uint8_t rd, uint8_t rr) {
    uint8_t carry = state->sreg & 1;
    uint8_t lhs = state->gpr[rd];
    uint8_t rhs = state->gpr[rr];
    uint8_t result = static_cast<uint8_t>(lhs + rhs + carry);
    state->gpr[rd] = result;
    bool d7 = (lhs & 0x80) != 0;
    bool s7 = (rhs & 0x80) != 0;
    bool r7 = (result & 0x80) != 0;
    bool d3 = (lhs & 0x08) != 0;
    bool s3 = (rhs & 0x08) != 0;
    bool r3 = (result & 0x08) != 0;
    bool c = (d7 && s7) || (s7 && !r7) || (!r7 && d7);
    bool z = (result == 0);
    bool n = r7;
    bool v = (d7 && s7 && !r7) || (!d7 && !s7 && r7);
    bool h = (d3 && s3) || (s3 && !r3) || (!r3 && d3);
    bool s = n ^ v;
    state->sreg = (state->sreg & 0xC0) | sreg_to_byte(c, z, n, v, s, h, false, false);
}

void jit_sbc(JitState* state, uint8_t rd, uint8_t rr) {
    uint8_t old_sreg = state->sreg;
    uint8_t carry = old_sreg & 1;
    uint8_t lhs = state->gpr[rd];
    uint8_t rhs = state->gpr[rr];
    uint8_t result = static_cast<uint8_t>(lhs - rhs - carry);
    state->gpr[rd] = result;
    bool d7 = (lhs & 0x80) != 0;
    bool s7 = (rhs & 0x80) != 0;
    bool r7 = (result & 0x80) != 0;
    bool d3 = (lhs & 0x08) != 0;
    bool s3 = (rhs & 0x08) != 0;
    bool r3 = (result & 0x08) != 0;
    bool c = (!d7 && s7) || (s7 && r7) || (r7 && !d7);
    bool z = ((old_sreg & 2) != 0) && (result == 0);
    bool n = r7;
    bool v = (d7 && !s7 && !r7) || (!d7 && s7 && r7);
    bool h = (!d3 && s3) || (s3 && r3) || (r3 && !d3);
    bool s = n ^ v;
    state->sreg = (state->sreg & 0xC0) | sreg_to_byte(c, z, n, v, s, h, false, false);
}

void jit_cpc(JitState* state, uint8_t rd, uint8_t rr) {
    uint8_t old_sreg = state->sreg;
    uint8_t carry = old_sreg & 1;
    uint8_t lhs = state->gpr[rd];
    uint8_t rhs = state->gpr[rr];
    uint8_t result = static_cast<uint8_t>(lhs - rhs - carry);
    bool d7 = (lhs & 0x80) != 0;
    bool s7 = (rhs & 0x80) != 0;
    bool r7 = (result & 0x80) != 0;
    bool d3 = (lhs & 0x08) != 0;
    bool s3 = (rhs & 0x08) != 0;
    bool r3 = (result & 0x08) != 0;
    bool c = (!d7 && s7) || (s7 && r7) || (r7 && !d7);
    bool z = ((old_sreg & 2) != 0) && (result == 0);
    bool n = r7;
    bool v = (d7 && !s7 && !r7) || (!d7 && s7 && r7);
    bool h = (!d3 && s3) || (s3 && r3) || (r3 && !d3);
    bool s = n ^ v;
    state->sreg = (state->sreg & 0xC0) | sreg_to_byte(c, z, n, v, s, h, false, false);
}

// Flag-preservation helper for instructions that don't modify C/H
static void sreg_preserve_c(JitState* state, uint8_t c, uint8_t z, uint8_t n, uint8_t v, uint8_t s) {
    state->sreg = (state->sreg & 0xE0) | c | (z << 1) | (n << 2) | (v << 3) | (s << 4);
}

void jit_com(JitState* state, uint8_t rd) {
    uint8_t val = state->gpr[rd];
    uint8_t result = static_cast<uint8_t>(0xFF - val);
    state->gpr[rd] = result;
    uint8_t r7 = (result >> 7) & 1;
    sreg_preserve_c(state, 1, result == 0, r7, 0, r7);
}

void jit_neg(JitState* state, uint8_t rd) {
    uint8_t val = state->gpr[rd];
    uint8_t result = static_cast<uint8_t>(0 - val);
    state->gpr[rd] = result;
    bool r7 = (result & 0x80) != 0;
    bool d3 = (val & 0x08) != 0;
    bool r3 = (result & 0x08) != 0;
    bool z = (result == 0);
    bool n = r7;
    bool v = (result == 0x80);
    bool s = n ^ v;
    bool c = (result != 0);
    bool h = d3 || r3;
    state->sreg = (state->sreg & 0xC0) | sreg_to_byte(c, z, n, v, s, h, false, false);
}

void jit_inc(JitState* state, uint8_t rd) {
    uint8_t val = state->gpr[rd];
    uint8_t result = static_cast<uint8_t>(val + 1);
    state->gpr[rd] = result;
    uint8_t r7 = (result >> 7) & 1;
    sreg_preserve_c(state, state->sreg & 1, result == 0, r7, result == 0x80, r7 ^ (result == 0x80));
}

void jit_dec(JitState* state, uint8_t rd) {
    uint8_t val = state->gpr[rd];
    uint8_t result = static_cast<uint8_t>(val - 1);
    state->gpr[rd] = result;
    uint8_t r7 = (result >> 7) & 1;
    sreg_preserve_c(state, state->sreg & 1, result == 0, r7, result == 0x7F, r7 ^ (result == 0x7F));
}

void jit_sbi(JitState* state, uint8_t io_offset, uint8_t bit_index) {
    uint16_t addr = state->bus->io_address(io_offset);
    state->bus->set_in_rmw(true);
    uint8_t val = jit_read_data(state, addr);
    state->bus->set_in_rmw(false);
    val |= static_cast<uint8_t>(1u << bit_index);
    jit_write_data(state, addr, val);
}

void jit_cbi(JitState* state, uint8_t io_offset, uint8_t bit_index) {
    uint16_t addr = state->bus->io_address(io_offset);
    state->bus->set_in_rmw(true);
    uint8_t val = jit_read_data(state, addr);
    state->bus->set_in_rmw(false);
    val &= static_cast<uint8_t>(~(1u << bit_index));
    jit_write_data(state, addr, val);
}

void jit_mul(JitState* state, uint8_t rd, uint8_t rr) {
    uint16_t product = static_cast<uint16_t>(state->gpr[rd]) * static_cast<uint16_t>(state->gpr[rr]);
    state->gpr[0] = static_cast<uint8_t>(product & 0xFF);
    state->gpr[1] = static_cast<uint8_t>((product >> 8) & 0xFF);
    bool z = (product == 0);
    bool c = (product & 0x8000) != 0;
    state->sreg = (state->sreg & 0xFC) | (c ? 1u : 0u) | (z ? 2u : 0u);
}

void jit_adiw(JitState* state, uint8_t pair, uint8_t imm) {
    uint8_t lo = static_cast<uint8_t>(24 + pair * 2);
    uint16_t val = static_cast<uint16_t>(state->gpr[lo]) |
                   (static_cast<uint16_t>(state->gpr[lo + 1]) << 8);
    uint16_t result = static_cast<uint16_t>(val + imm);
    state->gpr[lo] = static_cast<uint8_t>(result & 0xFF);
    state->gpr[lo + 1] = static_cast<uint8_t>((result >> 8) & 0xFF);
    bool r15 = (result >> 15) != 0;
    bool v15 = (val >> 15) != 0;
    bool c = v15 && !r15;
    bool v = !v15 && r15;
    bool n = r15;
    bool z = (result == 0);
    bool s = n ^ v;
    state->sreg = (state->sreg & 0xE0) | (c ? 1u : 0u) | (z ? 2u : 0u) | (n ? 4u : 0u) |
                  (v ? 8u : 0u) | (s ? 16u : 0u);
}

void jit_sbiw(JitState* state, uint8_t pair, uint8_t imm) {
    uint8_t lo = static_cast<uint8_t>(24 + pair * 2);
    uint16_t val = static_cast<uint16_t>(state->gpr[lo]) |
                   (static_cast<uint16_t>(state->gpr[lo + 1]) << 8);
    uint16_t result = static_cast<uint16_t>(val - imm);
    state->gpr[lo] = static_cast<uint8_t>(result & 0xFF);
    state->gpr[lo + 1] = static_cast<uint8_t>((result >> 8) & 0xFF);
    bool r15 = (result >> 15) != 0;
    bool v15 = (val >> 15) != 0;
    bool c = !v15 && r15;
    bool v = v15 && !r15;
    bool n = r15;
    bool z = (result == 0);
    bool s = n ^ v;
    state->sreg = (state->sreg & 0xE0) | (c ? 1u : 0u) | (z ? 2u : 0u) | (n ? 4u : 0u) |
                  (v ? 8u : 0u) | (s ? 16u : 0u);
}

// Subroutine helpers
void jit_rcall(JitState* state, uint32_t return_pc) {
    jit_write_data(state, state->sp, static_cast<uint8_t>(return_pc & 0xFF));
    state->sp--;
    jit_write_data(state, state->sp, static_cast<uint8_t>((return_pc >> 8) & 0xFF));
    state->sp--;
}

void jit_ret(JitState* state) {
    state->sp++;
    uint8_t high = jit_read_data(state, state->sp);
    state->sp++;
    uint8_t low = jit_read_data(state, state->sp);
    state->pc = static_cast<uint32_t>(low) | (static_cast<uint32_t>(high) << 8);
}

void jit_reti(JitState* state) {
    // Pop PC from stack (same as RET)
    state->sp++;
    uint8_t high = jit_read_data(state, state->sp);
    state->sp++;
    uint8_t low = jit_read_data(state, state->sp);
    state->pc = static_cast<uint32_t>(low) | (static_cast<uint32_t>(high) << 8);

    // Classic AVR sets I-flag in SREG on RETI; AVR8X/XMEGA leaves SREG.I untouched.
    if (state->bus == nullptr || state->bus->cpu_int() == nullptr) {
        state->sreg |= 0x80U;
    }

    // Decrement interrupt depth (don't underflow)
    if (state->interrupt_depth > 0) {
        state->interrupt_depth--;
    }

    // One-instruction delay before next interrupt
    state->interrupt_delay = 1;

    // Notify peripherals (e.g., CPUINT) that RETI executed
    if (state->bus != nullptr) {
        state->bus->on_reti();
    }
}

} // extern "C"

// ---------------------------------------------------------------------------
// AVR opcode decode helpers (static, in namespace scope)
// ---------------------------------------------------------------------------
static constexpr uint8_t rd5(u16 op) { return static_cast<uint8_t>((op >> 4) & 0x1F); }
static constexpr uint8_t rr5(u16 op) {
    return static_cast<uint8_t>(((op >> 5) & 0x10) | (op & 0x0F));
}
static constexpr uint8_t reg4_high(u16 op) { return static_cast<uint8_t>(16 + ((op >> 4) & 0xF)); }
static constexpr uint8_t imm8_ldi(u16 op) {
    return static_cast<uint8_t>(((op >> 4) & 0xF0) | (op & 0x0F));
}

// 8-bit register MOV: dst = src, using MOV r/m8, r8 (0x88 /r)
static void emit_mov8(CodeBuffer& buf, Reg8 dst, Reg8 src) {
    // opcode 88 /r: MOV r/m8, r8 (dst is r/m8, src is r8)
    buf.rex(false, static_cast<uint8_t>(src) >= 8, false, static_cast<uint8_t>(dst) >= 8);
    buf.emit8(0x88);
    buf.modrm(3, static_cast<uint8_t>(src) & 7, static_cast<uint8_t>(dst) & 7);
}

// ---------------------------------------------------------------------------
// AvrJit implementation
// ---------------------------------------------------------------------------
AvrJit::AvrJit() {}

AvrJit::~AvrJit() {
    executing_ = false;
    invalidate_all();
    release_all_slabs();
}

void AvrJit::release_all_slabs() noexcept {
#ifndef _WIN32
    for (auto& slab : code_slabs_) {
        if (slab.base != nullptr && slab.size > 0) {
            munmap(slab.base, slab.size);
        }
    }
#endif
    code_slabs_.clear();
}

void* AvrJit::emit_to_arena(const uint8_t* data, size_t size, bool& owns_code_out) {
#ifdef _WIN32
    owns_code_out = true;
    void* exec_mem = allocate_executable(size);
    if (!exec_mem) return nullptr;
    memcpy(exec_mem, data, size);
    DWORD old_protect = 0;
    if (!VirtualProtect(exec_mem, size, PAGE_EXECUTE_READ, &old_protect)) {
        free_executable(exec_mem, size);
        return nullptr;
    }
    return exec_mem;
#else
    owns_code_out = false;
    static constexpr size_t kDefaultSlabSize = 256U * 1024U;
    const size_t page_size = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    const size_t page_mask = page_size - 1U;

    CodeSlab* slab = code_slabs_.empty() ? nullptr : &code_slabs_.back();
    size_t offset = 0;
    if (slab != nullptr) {
        offset = (slab->used + 15U) & ~size_t(15U);
        if (offset + size > slab->size) {
            slab = nullptr;
        }
    }
    if (slab == nullptr) {
        const size_t slab_size = ((std::max(kDefaultSlabSize, size) + page_mask) & ~page_mask);
        void* base = mmap(nullptr, slab_size, PROT_READ | PROT_WRITE,
                          MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (base == MAP_FAILED) return nullptr;
        code_slabs_.push_back(CodeSlab{base, slab_size, 0, 0});
        slab = &code_slabs_.back();
        offset = 0;
    }

    auto* base_bytes = static_cast<uint8_t*>(slab->base);
    const size_t start_page = offset & ~page_mask;
    const size_t end_page = (offset + size + page_mask) & ~page_mask;

    // Preserve strict W^X: if this block starts on a page already flipped to RX,
    // briefly flip only the overlapping page(s) back to RW for memcpy, then RX.
    if (start_page < slab->rx_end) {
        const size_t rw_end = std::min(slab->rx_end, end_page);
        if (mprotect(base_bytes + start_page, rw_end - start_page, PROT_READ | PROT_WRITE) != 0) {
            return nullptr;
        }
    }

    memcpy(base_bytes + offset, data, size);

    if (mprotect(base_bytes + start_page, end_page - start_page, PROT_READ | PROT_EXEC) != 0) {
        return nullptr;
    }

    slab->used = offset + size;
    if (end_page > slab->rx_end) {
        slab->rx_end = end_page;
    }
    return base_bytes + offset;
#endif
}

void* AvrJit::allocate_executable(size_t size) {
#ifdef _WIN32
    void* ptr = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    return ptr;
#else
    long page_size = sysconf(_SC_PAGESIZE);
    size_t alloc_size = ((size + page_size - 1) / page_size) * page_size;
    void* ptr = mmap(nullptr, alloc_size, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return (ptr == MAP_FAILED) ? nullptr : ptr;
#endif
}

void AvrJit::free_executable(void* ptr, size_t size) {
    if (!ptr) return;
#ifdef _WIN32
    (void)size;
    VirtualFree(ptr, 0, MEM_RELEASE);
#else
    long page_size = sysconf(_SC_PAGESIZE);
    size_t alloc_size = ((size + page_size - 1) / page_size) * page_size;
    munmap(ptr, alloc_size);
#endif
}

void AvrJit::invalidate_all() {
    if (executing_) {
        pending_invalidate_ = true;
        return;
    }
    for (auto& [pc, block] : cache_.blocks)
        block.release_code();
    cache_.blocks.clear();
    std::fill(blocks_by_pc_.begin(), blocks_by_pc_.end(), nullptr);
#ifndef _WIN32
    // Keep the first slab allocated for instant reuse; unmap overflow slabs.
    while (code_slabs_.size() > 1U) {
        auto& extra = code_slabs_.back();
        if (extra.base != nullptr && extra.size > 0) {
            munmap(extra.base, extra.size);
        }
        code_slabs_.pop_back();
    }
    if (!code_slabs_.empty()) {
        auto& first = code_slabs_[0];
        if (first.rx_end > 0) {
            mprotect(first.base, first.rx_end, PROT_READ | PROT_WRITE);
        }
        first.used = 0;
        first.rx_end = 0;
    }
#endif
}

// ---------------------------------------------------------------------------
// Windows x64 calling-convention helpers
// System V (non-Windows): RDI=arg0, RSI=arg1, RDX=arg2, RCX=arg3
// Windows x64:           RCX=arg0, RDX=arg1, R8=arg2,  R9=arg3
// Shadow space: 32 bytes + 8-byte alignment = 40 bytes subtracted from RSP
//
// WARNING: buf.mov(Reg64::r8, imm) requires REX.B=1 in the emitted MOV,
// otherwise it encodes as MOV RAX, imm. The x86_assembler fix for this
// was commit 63ef405 — do NOT replace with rexw().
// ---------------------------------------------------------------------------
#ifdef _WIN32
#define JIT_CALL_1ARG(func_) \
    buf.mov(Reg64::rcx, Reg64::r14); \
    buf.sub_imm8(Reg64::rsp, 32); \
    buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(func_)); \
    buf.call(Reg64::r11); \
    buf.add_imm8(Reg64::rsp, 32)
#define JIT_CALL_2ARG(func_, a1_) \
    buf.mov(Reg64::rcx, Reg64::r14); \
    buf.mov(Reg64::rdx, (a1_)); \
    buf.sub_imm8(Reg64::rsp, 32); \
    buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(func_)); \
    buf.call(Reg64::r11); \
    buf.add_imm8(Reg64::rsp, 32)
#define JIT_CALL_3ARG(func_, a1_, a2_) \
    buf.mov(Reg64::rcx, Reg64::r14); \
    buf.mov(Reg64::rdx, (a1_)); \
    buf.mov(Reg64::r8, (a2_)); \
    buf.sub_imm8(Reg64::rsp, 32); \
    buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(func_)); \
    buf.call(Reg64::r11); \
    buf.add_imm8(Reg64::rsp, 32)
#else
#define JIT_CALL_1ARG(func_) \
    buf.mov(Reg64::rdi, Reg64::r14); \
    buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(func_)); \
    buf.call(Reg64::r11)
#define JIT_CALL_2ARG(func_, a1_) \
    buf.mov(Reg64::rdi, Reg64::r14); \
    buf.mov(Reg64::rsi, (a1_)); \
    buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(func_)); \
    buf.call(Reg64::r11)
#define JIT_CALL_3ARG(func_, a1_, a2_) \
    buf.mov(Reg64::rdi, Reg64::r14); \
    buf.mov(Reg64::rsi, (a1_)); \
    buf.mov(Reg64::rdx, (a2_)); \
    buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(func_)); \
    buf.call(Reg64::r11)
#endif

// Helper: emit call to a C++ flag helper.
// Expects: RAX = result, RDX = original Rd value, RCX = Rr value
// Clobbers: RDI/RCX, RSI/RDX, RDX/R8, RCX/R9, RAX, R11
// ---------------------------------------------------------------------------
static void emit_flag_call(CodeBuffer& buf, const void* helper_addr) {
#ifdef _WIN32
    buf.mov(Reg64::r8, Reg64::rcx);
    buf.mov(Reg64::rcx, Reg64::r14);
    buf.mov(Reg64::rdx, Reg64::rdx);
    buf.mov(Reg64::r9, Reg64::rax);
    buf.sub_imm8(Reg64::rsp, 32);
    buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(helper_addr));
    buf.call(Reg64::r11);
    buf.add_imm8(Reg64::rsp, 32);
#else
    buf.mov(Reg64::rdi, Reg64::r14);
    buf.mov(Reg64::rsi, Reg64::rdx);
    buf.mov(Reg64::rdx, Reg64::rcx);
    buf.mov(Reg64::rcx, Reg64::rax);
    buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(helper_addr));
    buf.call(Reg64::r11);
#endif
}

// Helper: emit MOV [R14+32], imm32 (set state->pc)
static void emit_set_pc(CodeBuffer& buf, uint32_t pc) {
    buf.rex(false, false, false, true);
    buf.emit8(0xC7);
    buf.modrm(1, 0, 6); // mod=01, reg=0, rm=6
    buf.emit8(32);      // offset of pc in JitState
    buf.emit32(pc);
}

static inline void emit_flush_cycles(CodeBuffer& buf, uint64_t& block_cycles) {
    if (block_cycles > 0) {
        buf.add_membase_imm32(Reg64::r14, 80, static_cast<uint32_t>(block_cycles));
        block_cycles = 0;
    }
}

static constexpr bool is_avr8l_unsupported_opcode(const u16 op) noexcept {
    if ((op & 0xFC00U) == 0x9C00U) return true; // MUL
    if ((op & 0xFF00U) == 0x0200U) return true; // MULS
    if ((op & 0xFF00U) == 0x0300U) return true; // MULSU/FMUL/FMULS/FMULSU
    if ((op & 0xFE00U) == 0x9600U) return true; // ADIW/SBIW
    if ((op & 0xFE0CU) == 0x940CU) return true; // JMP/CALL
    if (op == 0x9419U || op == 0x9519U) return true; // EIJMP/EICALL
    if (op == 0x95C8U || op == 0x95D8U || op == 0x95E8U || op == 0x95F8U) return true; // LPM/ELPM/SPM
    if ((op & 0xFE0CU) == 0x9004U) return true; // LPM/ELPM Rd,Z(+)
    if ((op & 0xFF0FU) == 0x940BU) return true; // DES
    if ((op & 0xFF00U) == 0x0100U) return true; // MOVW
    if ((op & 0xF000U) == 0x8000U && (op & 0x0C07U) != 0U) return true; // LDD/STD q!=0 (0xA000..0xAFFF is valid AVR8L 1-word LDS/STS)
    if ((op & 0xFE0CU) == 0x9204U) return true; // XCH/LAS/LAC/LAT
    if ((op & 0xFE0FU) == 0x9000U || (op & 0xFE0FU) == 0x9200U) return true; // 2-word LDS/STS
    return false;
}

static constexpr bool is_2word_instruction(const u16 n, const bool is_avr8l) noexcept {
    if (is_avr8l) return false;
    return (n & 0xFE0FU) == 0x9000U ||
           (n & 0xFE0FU) == 0x9200U ||
           (n & 0xFE0EU) == 0x940CU ||
           (n & 0xFE0EU) == 0x940EU;
}

static inline uint32_t wrap_pc(const int64_t target, const uint32_t flash_size) noexcept {
    if (flash_size == 0U) return 0U;
    const int64_t fs = static_cast<int64_t>(flash_size);
    int64_t wrapped = target % fs;
    if (wrapped < 0) wrapped += fs;
    return static_cast<uint32_t>(wrapped);
}

// ---------------------------------------------------------------------------
// translate_instruction: emit x86 code for one AVR instruction
// pc = address of this instruction (word address)
// Returns number of 16-bit words consumed (0 = can't JIT)
// ---------------------------------------------------------------------------
uint32_t AvrJit::translate_instruction(CodeBuffer& buf, u16 opcode,
                                       uint32_t pc, bool& block_ended,
                                       uint64_t& block_cycles,
                                       uint32_t insn_count,
                                       std::vector<EarlyExitPatch>& early_exits,
                                       CodeBuffer::Label* skip_patch_out) {
    if (is_avr8l_ && is_avr8l_unsupported_opcode(opcode)) {
        return 0; // AVR8L unsupported opcodes execute as 1-cycle NOPs in interpreter
    }
    u16 high = opcode & 0xF000;

    switch (high) {
    case 0x0000: case 0x1000: {
        if (opcode == 0x0000) { // NOP
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // MOVW Rd, Rr (0x01xx) — dddd = Rd/2, rrrr = Rr/2
        if ((opcode & 0xFF00) == 0x0100) {
            uint8_t rd = static_cast<uint8_t>(((opcode >> 4) & 0x0F) * 2);
            uint8_t rr = static_cast<uint8_t>((opcode & 0x0F) * 2);
            buf.movzx_membase(Reg64::rax, Reg64::r14, rr);
            buf.mov_membase8(Reg8::al, Reg64::r14, rd);
            buf.movzx_membase(Reg64::rax, Reg64::r14, rr + 1);
            buf.mov_membase8(Reg8::al, Reg64::r14, rd + 1);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // CP (0x14xx) - Compare registers
        if ((opcode & 0xFC00) == 0x1400) {
            uint8_t rd = rd5(opcode);
            uint8_t rr = rr5(opcode);
            buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
            buf.mov(Reg64::rdx, Reg64::rax);
            buf.movzx_membase(Reg64::rcx, Reg64::r14, rr);
            buf.sub8(Reg8::al, Reg8::cl);
            emit_flag_call(buf, reinterpret_cast<void*>(&jit_sub_flags));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // ADC Rd, Rr (0x1Cxx) — add with carry
        if ((opcode & 0xFC00) == 0x1C00) {
            uint8_t rd = rd5(opcode);
            uint8_t rr = rr5(opcode);
            JIT_CALL_3ARG(&jit_adc, static_cast<int32_t>(rd), static_cast<int32_t>(rr));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // ADD Rd, Rr (0x0Cxx)
        if ((opcode & 0xFC00) == 0x0C00) {
            uint8_t rd = rd5(opcode);
            uint8_t rr = rr5(opcode);
            buf.movzx_membase(Reg64::rcx, Reg64::r14, rr);
            buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
            buf.mov(Reg64::rdx, Reg64::rax);
            buf.add8(Reg8::al, Reg8::cl);
            buf.mov_membase8(Reg8::al, Reg64::r14, rd);
            emit_flag_call(buf, reinterpret_cast<void*>(&jit_add_flags));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // SUB Rd, Rr (0x18xx)
        if ((opcode & 0xFC00) == 0x1800) {
            uint8_t rd = rd5(opcode);
            uint8_t rr = rr5(opcode);
            buf.movzx_membase(Reg64::rcx, Reg64::r14, rr);
            buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
            buf.mov(Reg64::rdx, Reg64::rax);
            buf.sub8(Reg8::al, Reg8::cl);
            buf.mov_membase8(Reg8::al, Reg64::r14, rd);
            emit_flag_call(buf, reinterpret_cast<void*>(&jit_sub_flags));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // SBC Rd, Rr (0x08xx) — subtract with carry
        if ((opcode & 0xFC00) == 0x0800) {
            uint8_t rd = rd5(opcode);
            uint8_t rr = rr5(opcode);
            JIT_CALL_3ARG(&jit_sbc, static_cast<int32_t>(rd), static_cast<int32_t>(rr));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // CPC Rd, Rr (0x04xx) — compare with carry (no write)
        if ((opcode & 0xFC00) == 0x0400) {
            uint8_t rd = rd5(opcode);
            uint8_t rr = rr5(opcode);
            JIT_CALL_3ARG(&jit_cpc, static_cast<int32_t>(rd), static_cast<int32_t>(rr));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        return 0;
    }

    case 0x2000: case 0x2400: case 0x2800: case 0x2C00: {
        // AND (0x2xxx), EOR (0x24xx), OR (0x28xx), MOV (0x2Cxx)
        uint8_t rd = rd5(opcode);
        uint8_t rr = rr5(opcode);

        // Load Rr into DL
        buf.movzx_membase(Reg64::rcx, Reg64::r14, rr);
        // Load Rd into AL
        buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
        // Save original Rd in EDX
        buf.mov(Reg64::rdx, Reg64::rax);

        if ((opcode & 0xFC00) == 0x2000)       // AND
            buf.and8(Reg8::al, Reg8::cl);
        else if ((opcode & 0xFC00) == 0x2400)  // EOR
            buf.xor8(Reg8::al, Reg8::cl);
        else if ((opcode & 0xFC00) == 0x2800)  // OR
            buf.or8(Reg8::al, Reg8::cl);
        else                                    // MOV
            emit_mov8(buf, Reg8::al, Reg8::cl);

        // Store result to gpr[rd]
        buf.mov_membase8(Reg8::al, Reg64::r14, rd);

        // Update flags (except for MOV)
        if ((opcode & 0xFC00) != 0x2C00) {
            buf.movzx_membase(Reg64::rax, Reg64::r14, rd); // reload result
            emit_flag_call(buf, reinterpret_cast<void*>(&jit_logic_flags));
        }
        emit_set_pc(buf, pc + 1);
        return 1;
    }

    case 0x3000: // CPI Rd, K
    case 0x5000: // SUBI Rd, K
    {
        uint8_t rd = reg4_high(opcode);
        uint8_t imm = imm8_ldi(opcode);

        buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
        if ((opcode & 0xF000) == 0x3000) { // CPI (no store)
            buf.mov(Reg64::rdx, Reg64::rax);
            buf.cmp_al_imm8(imm);
            buf.mov(Reg64::rcx, static_cast<int32_t>(imm));
            // Recompute result for flag helper
            buf.sub_al_imm8(imm); // AL = Rd - imm = result
            emit_flag_call(buf, reinterpret_cast<void*>(&jit_sub_flags));
        } else { // SUBI (store result)
            buf.mov(Reg64::rdx, Reg64::rax);
            buf.sub_al_imm8(imm);
            buf.mov_membase8(Reg8::al, Reg64::r14, rd);
            buf.mov(Reg64::rcx, static_cast<int32_t>(imm));
            emit_flag_call(buf, reinterpret_cast<void*>(&jit_sub_flags));
        }
        emit_set_pc(buf, pc + 1);
        return 1;
    }

    case 0x4000: { // SBCI Rd, K
        uint8_t rd = reg4_high(opcode);
        uint8_t imm = imm8_ldi(opcode);
        JIT_CALL_3ARG(&jit_sbci, static_cast<int32_t>(rd), static_cast<int32_t>(imm));
        emit_set_pc(buf, pc + 1);
        return 1;
    }

    case 0x7000: // ANDI Rd, K
    case 0x6000: // ORI Rd, K
    {
        uint8_t rd = reg4_high(opcode);
        uint8_t imm = imm8_ldi(opcode);

        buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
        buf.mov(Reg64::rdx, Reg64::rax);

        if ((opcode & 0xF000) == 0x6000)
            buf.or_al_imm8(imm);
        else
            buf.and_al_imm8(imm);

        buf.mov_membase8(Reg8::al, Reg64::r14, rd);
        buf.mov(Reg64::rcx, static_cast<int32_t>(imm));
        buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
        emit_flag_call(buf, reinterpret_cast<void*>(&jit_logic_flags));
        emit_set_pc(buf, pc + 1);
        return 1;
    }

    case 0x8000: case 0x9000: case 0xA000: case 0xB000: {
        // RET (0x9508) and RETI (0x9518) — both JIT-compiled. RETI handles I-flag
        // re-enable, interrupt_depth decrement, and bus->on_reti() via jit_reti().
        if (opcode == 0x9508) {
            if (flash_size_ > 65536U) return 0; // 22-bit PC fallback to interpreter
            emit_flush_cycles(buf, block_cycles);
            JIT_CALL_1ARG(&jit_ret);
            buf.add_membase_imm32(Reg64::r14, 80, 3);
            block_ended = true;
            return 1;
        }
        if (opcode == 0x9518) {
            if (flash_size_ > 65536U) return 0; // 22-bit PC fallback to interpreter
            emit_flush_cycles(buf, block_cycles);
            JIT_CALL_1ARG(&jit_reti);
            buf.add_membase_imm32(Reg64::r14, 80, 3); // +3 here + 1 epilogue = 4 cycles (16-bit PC)
            block_ended = true;
            return 1;
        }

        if (is_avr8l_ && (opcode & 0xF000U) == 0xA000U) {
            return 0; // AVR8L 1-word LDS/STS fallback to interpreter
        }

        // LDD Y+q: (opcode & 0xD208) == 0x8008
        if ((opcode & 0xD208) == 0x8008) {
            uint8_t dest = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            uint8_t q = static_cast<uint8_t>(((opcode >> 8) & 0x20) | ((opcode >> 7) & 0x18) | (opcode & 0x07));
            emit_flush_cycles(buf, block_cycles);
            // Load Y pointer: Y = gpr[28] | (gpr[29] << 8)
            buf.movzx_membase(Reg64::rax, Reg64::r14, 28); // low byte
            buf.movzx_membase(Reg64::rcx, Reg64::r14, 29); // high byte
            buf.shl32_imm(Reg32::ecx, 8);
            buf.or32(Reg32::eax, Reg32::ecx); // EAX = Y
            buf.add32_imm(Reg32::eax, q);     // EAX = Y + q
            // Call jit_read_data(state, addr)
            JIT_CALL_2ARG(&jit_read_data, Reg64::rax);
            // Store result in gpr[dest]
            buf.mov_membase8(Reg8::al, Reg64::r14, dest);
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // LDD Z+q: (opcode & 0xD208) == 0x8000
        if ((opcode & 0xD208) == 0x8000) {
            uint8_t dest = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            uint8_t q = static_cast<uint8_t>(((opcode >> 8) & 0x20) | ((opcode >> 7) & 0x18) | (opcode & 0x07));
            emit_flush_cycles(buf, block_cycles);
            buf.movzx_membase(Reg64::rax, Reg64::r14, 30);
            buf.movzx_membase(Reg64::rcx, Reg64::r14, 31);
            buf.shl32_imm(Reg32::ecx, 8);
            buf.or32(Reg32::eax, Reg32::ecx);
            buf.add32_imm(Reg32::eax, q);
            JIT_CALL_2ARG(&jit_read_data, Reg64::rax);
            buf.mov_membase8(Reg8::al, Reg64::r14, dest);
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // STD Y+q: (opcode & 0xD208) == 0x8208
        if ((opcode & 0xD208) == 0x8208) {
            uint8_t src = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            uint8_t q = static_cast<uint8_t>(((opcode >> 8) & 0x20) | ((opcode >> 7) & 0x18) | (opcode & 0x07));
            emit_flush_cycles(buf, block_cycles);
            buf.movzx_membase(Reg64::rax, Reg64::r14, 28);
            buf.movzx_membase(Reg64::rcx, Reg64::r14, 29);
            buf.shl32_imm(Reg32::ecx, 8);
            buf.or32(Reg32::eax, Reg32::ecx);
            buf.add32_imm(Reg32::eax, q);
            emit_set_pc(buf, pc + 1);
            // Load value to write
#ifdef _WIN32
            buf.movzx_membase(Reg64::r8, Reg64::r14, src);
            buf.mov(Reg64::rcx, Reg64::r14);
            buf.mov(Reg64::rdx, Reg64::rax);
            buf.sub_imm8(Reg64::rsp, 32);
            buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(&jit_write_data));
            buf.call(Reg64::r11);
            buf.add_imm8(Reg64::rsp, 32);
#else
            buf.movzx_membase(Reg64::rdx, Reg64::r14, src);
            buf.mov(Reg64::rdi, Reg64::r14);
            buf.mov(Reg64::rsi, Reg64::rax);
            buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(&jit_write_data));
            buf.call(Reg64::r11);
#endif
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            // If dynamic STD triggered reset/interrupt exit (cycle_budget_limit == 0), exit block immediately
            buf.mov_load_reg(Reg64::rax, Reg64::r14, 96);
            buf.test(Reg64::rax, Reg64::rax);
            early_exits.push_back({buf.jz_forward(), insn_count + 1});
            // If dynamic STD targeted SREG (I=1) or SPMCSR (SPMEN=1), exit block immediately
            buf.movzx_membase(Reg64::rax, Reg64::r14, 65);
            buf.movzx_membase(Reg64::rcx, Reg64::r14, 66);
            buf.or8(Reg8::al, Reg8::cl);
            buf.test8_imm(Reg8::al, 0xFF);
            early_exits.push_back({buf.jnz_forward(), insn_count + 1});
            return 1;
        }

        // STD Z+q: (opcode & 0xD208) == 0x8200
        if ((opcode & 0xD208) == 0x8200) {
            uint8_t src = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            uint8_t q = static_cast<uint8_t>(((opcode >> 8) & 0x20) | ((opcode >> 7) & 0x18) | (opcode & 0x07));
            emit_flush_cycles(buf, block_cycles);
            buf.movzx_membase(Reg64::rax, Reg64::r14, 30);
            buf.movzx_membase(Reg64::rcx, Reg64::r14, 31);
            buf.shl32_imm(Reg32::ecx, 8);
            buf.or32(Reg32::eax, Reg32::ecx);
            buf.add32_imm(Reg32::eax, q);
            emit_set_pc(buf, pc + 1);
#ifdef _WIN32
            buf.movzx_membase(Reg64::r8, Reg64::r14, src);
            buf.mov(Reg64::rcx, Reg64::r14);
            buf.mov(Reg64::rdx, Reg64::rax);
            buf.sub_imm8(Reg64::rsp, 32);
            buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(&jit_write_data));
            buf.call(Reg64::r11);
            buf.add_imm8(Reg64::rsp, 32);
#else
            buf.movzx_membase(Reg64::rdx, Reg64::r14, src);
            buf.mov(Reg64::rdi, Reg64::r14);
            buf.mov(Reg64::rsi, Reg64::rax);
            buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(&jit_write_data));
            buf.call(Reg64::r11);
#endif
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            buf.mov_load_reg(Reg64::rax, Reg64::r14, 96);
            buf.test(Reg64::rax, Reg64::rax);
            early_exits.push_back({buf.jz_forward(), insn_count + 1});
            buf.movzx_membase(Reg64::rax, Reg64::r14, 65);
            buf.movzx_membase(Reg64::rcx, Reg64::r14, 66);
            buf.or8(Reg8::al, Reg8::cl);
            buf.test8_imm(Reg8::al, 0xFF);
            early_exits.push_back({buf.jnz_forward(), insn_count + 1});
            return 1;
        }

        // IN: (opcode & 0xF800) == 0xB000 — calls jit_read_data for peripheral sync
        if ((opcode & 0xF800) == 0xB000) {
            uint8_t reg = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            uint8_t io_offset = static_cast<uint8_t>(((opcode >> 5) & 0x30) | (opcode & 0x0F));
            uint16_t data_addr = io_base_ + io_offset;
            if (data_addr == sreg_address_) {
                buf.movzx_membase(Reg64::rax, Reg64::r14, 38); // al = JitState.sreg
            } else {
                emit_flush_cycles(buf, block_cycles);
                JIT_CALL_2ARG(&jit_read_data, static_cast<int32_t>(data_addr));
            }
            buf.mov_membase8(Reg8::al, Reg64::r14, reg);        // gpr[reg] = al
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // OUT: (opcode & 0xF800) == 0xB800
        if ((opcode & 0xF800) == 0xB800) {
            uint8_t reg = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            uint8_t io_offset = static_cast<uint8_t>(((opcode >> 5) & 0x30) | (opcode & 0x0F));
            uint16_t data_addr = io_base_ + io_offset;
            emit_flush_cycles(buf, block_cycles);
#ifdef _WIN32
            buf.movzx_membase(Reg64::r8, Reg64::r14, reg);
            buf.mov(Reg64::rcx, Reg64::r14);
            emit_set_pc(buf, pc + 1);
            buf.mov(Reg64::rdx, static_cast<int32_t>(data_addr));
            buf.sub_imm8(Reg64::rsp, 32);
            buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(&jit_write_data));
            buf.call(Reg64::r11);
            buf.add_imm8(Reg64::rsp, 32);
#else
            emit_set_pc(buf, pc + 1);
            buf.movzx_membase(Reg64::rdx, Reg64::r14, reg);
            buf.mov(Reg64::rdi, Reg64::r14);
            buf.mov(Reg64::rsi, static_cast<int32_t>(data_addr));
            buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(&jit_write_data));
            buf.call(Reg64::r11);
#endif
            if (data_addr == sreg_address_ ||
                (spmcsr_address_ != 0U && data_addr == spmcsr_address_)) {
                block_ended = true;
            } else {
                buf.mov_load_reg(Reg64::rax, Reg64::r14, 96);
                buf.test(Reg64::rax, Reg64::rax);
                early_exits.push_back({buf.jz_forward(), insn_count + 1});
            }
            return 1;
        }

        // PUSH: (opcode & 0xFE0F) == 0x920F
        if ((opcode & 0xFE0F) == 0x920F) {
            uint8_t reg = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            emit_flush_cycles(buf, block_cycles);
#ifdef _WIN32
            buf.movzx_membase(Reg64::rdx, Reg64::r14, reg);
            buf.mov(Reg64::rcx, Reg64::r14);
            buf.sub_imm8(Reg64::rsp, 32);
            buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(&jit_push));
            buf.call(Reg64::r11);
            buf.add_imm8(Reg64::rsp, 32);
#else
            buf.movzx_membase(Reg64::rsi, Reg64::r14, reg);
            buf.mov(Reg64::rdi, Reg64::r14);
            buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(&jit_push));
            buf.call(Reg64::r11);
#endif
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // POP: (opcode & 0xFE0F) == 0x900F
        if ((opcode & 0xFE0F) == 0x900F) {
            uint8_t reg = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            emit_flush_cycles(buf, block_cycles);
            JIT_CALL_1ARG(&jit_pop);
            buf.mov_membase8(Reg8::al, Reg64::r14, reg);
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // LSR Rd: (opcode & 0xFE0F) == 0x9406
        if ((opcode & 0xFE0F) == 0x9406) {
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            JIT_CALL_2ARG(&jit_lsr, static_cast<int32_t>(rd));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // ASR Rd: (opcode & 0xFE0F) == 0x9405
        if ((opcode & 0xFE0F) == 0x9405) {
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            JIT_CALL_2ARG(&jit_asr, static_cast<int32_t>(rd));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // ROR Rd: (opcode & 0xFE0F) == 0x9407
        if ((opcode & 0xFE0F) == 0x9407) {
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            JIT_CALL_2ARG(&jit_ror, static_cast<int32_t>(rd));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // LDS Rd, k: (opcode & 0xFE0F) == 0x9000 (2-word)
        if ((opcode & 0xFE0F) == 0x9000) {
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            if (pc + 1 < flash_size_) {
                uint16_t addr = flash_[pc + 1];
                emit_flush_cycles(buf, block_cycles);
                JIT_CALL_2ARG(&jit_read_data, static_cast<int32_t>(addr));
                buf.mov_membase8(Reg8::al, Reg64::r14, rd);
                buf.add_membase_imm32(Reg64::r14, 80, 1);
                emit_set_pc(buf, pc + 2);
                return 2;
            }
            return 0;
        }

        // STS k, Rr: (opcode & 0xFE0F) == 0x9200 (2-word)
        if ((opcode & 0xFE0F) == 0x9200) {
            uint8_t rr = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            if (pc + 1 < flash_size_) {
                uint16_t addr = flash_[pc + 1];
                emit_flush_cycles(buf, block_cycles);
                emit_set_pc(buf, pc + 2);
#ifdef _WIN32
                buf.movzx_membase(Reg64::r8, Reg64::r14, rr);
                buf.mov(Reg64::rcx, Reg64::r14);
                buf.mov(Reg64::rdx, static_cast<int32_t>(addr));
                buf.sub_imm8(Reg64::rsp, 32);
                buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(&jit_write_data));
                buf.call(Reg64::r11);
                buf.add_imm8(Reg64::rsp, 32);
#else
                buf.movzx_membase(Reg64::rdx, Reg64::r14, rr);
                buf.mov(Reg64::rdi, Reg64::r14);
                buf.mov(Reg64::rsi, static_cast<int32_t>(addr));
                buf.movabs(Reg64::r11, reinterpret_cast<uint64_t>(&jit_write_data));
                buf.call(Reg64::r11);
#endif
                buf.add_membase_imm32(Reg64::r14, 80, 1);
                if (addr == sreg_address_ ||
                    (spmcsr_address_ != 0U && addr == spmcsr_address_)) {
                    block_ended = true;
                } else {
                    buf.mov_load_reg(Reg64::rax, Reg64::r14, 96);
                    buf.test(Reg64::rax, Reg64::rax);
                    early_exits.push_back({buf.jz_forward(), insn_count + 1});
                }
                return 2;
            }
            return 0;
        }

        // BSET: (opcode & 0xFF8F) == 0x9408 - set bit in SREG
        if ((opcode & 0xFF8F) == 0x9408) {
            uint8_t bit = static_cast<uint8_t>((opcode >> 4) & 0x07);
            buf.or_membase_imm8(Reg64::r14, 38, static_cast<uint8_t>(1 << bit));
            if (bit == 7) { // SEI: set interrupt_delay = 1 and exit block so interpreter enforces delay
                buf.mov_membase_imm8(Reg64::r14, 65, 1);
                block_ended = true;
            }
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // BCLR: (opcode & 0xFF8F) == 0x9488 - clear bit in SREG
        if ((opcode & 0xFF8F) == 0x9488) {
            uint8_t bit = static_cast<uint8_t>((opcode >> 4) & 0x07);
            buf.and_membase_imm8(Reg64::r14, 38, static_cast<uint8_t>(~(1 << bit)));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // JMP: (opcode & 0xFE0E) == 0x940C (2-word)
        if ((opcode & 0xFE0E) == 0x940C) {
            if (pc + 1 >= flash_size_) return 0;
            uint16_t second = flash_[pc + 1];
            uint32_t target = (((static_cast<uint32_t>(opcode) & 0x01F0) << 13) |
                               ((static_cast<uint32_t>(opcode) & 0x0001) << 16) |
                               second);
            if (target >= flash_size_) return 0;
            buf.add_membase_imm32(Reg64::r14, 80, 2);
            emit_set_pc(buf, target);
            block_ended = true;
            return 2;
        }

        // CALL: (opcode & 0xFE0E) == 0x940E (2-word)
        if ((opcode & 0xFE0E) == 0x940E) {
            if (flash_size_ > 65536U) return 0; // 22-bit PC fallback to interpreter
            if (pc + 1 >= flash_size_) return 0;
            uint16_t second = flash_[pc + 1];
            uint32_t target = (((static_cast<uint32_t>(opcode) & 0x01F0) << 13) |
                               ((static_cast<uint32_t>(opcode) & 0x0001) << 16) |
                               second);
            if (target >= flash_size_) return 0;
            // Push return address
            emit_flush_cycles(buf, block_cycles);
            uint32_t return_pc = pc + 2;
            JIT_CALL_2ARG(&jit_rcall, static_cast<int64_t>(return_pc));
            buf.add_membase_imm32(Reg64::r14, 80, 3);
            // Set PC to target
            emit_set_pc(buf, target);
            block_ended = true;
            return 2;
        }

        // COM Rd: (opcode & 0xFE0F) == 0x9400
        if ((opcode & 0xFE0F) == 0x9400) {
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            JIT_CALL_2ARG(&jit_com, static_cast<int32_t>(rd));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // NEG Rd: (opcode & 0xFE0F) == 0x9401
        if ((opcode & 0xFE0F) == 0x9401) {
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            JIT_CALL_2ARG(&jit_neg, static_cast<int32_t>(rd));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // SWAP Rd: (opcode & 0xFE0F) == 0x9402 — no flags affected
        if ((opcode & 0xFE0F) == 0x9402) {
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
            buf.shl8_imm(Reg8::al, 4);
            buf.mov(Reg64::rcx, Reg64::rax);
            buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
            buf.shr8_imm(Reg8::al, 4);
            buf.or8(Reg8::al, Reg8::cl);
            // Mask to 8 bits
            buf.mov_membase8(Reg8::al, Reg64::r14, rd);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // INC Rd: (opcode & 0xFE0F) == 0x9403
        if ((opcode & 0xFE0F) == 0x9403) {
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            JIT_CALL_2ARG(&jit_inc, static_cast<int32_t>(rd));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // DEC Rd: (opcode & 0xFE0F) == 0x940A
        if ((opcode & 0xFE0F) == 0x940A) {
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            JIT_CALL_2ARG(&jit_dec, static_cast<int32_t>(rd));
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // SBI (0x9A00-0x9BFF): Set Bit in I/O Register
        if ((opcode & 0xFF00) == 0x9A00) {
            uint8_t io_offset = static_cast<uint8_t>((opcode >> 3) & 0x1F);
            uint8_t bit_index = static_cast<uint8_t>(opcode & 0x07);
            emit_flush_cycles(buf, block_cycles);
            JIT_CALL_3ARG(&jit_sbi, static_cast<int32_t>(io_offset), static_cast<int32_t>(bit_index));
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // CBI (0x9800-0x99FF): Clear Bit in I/O Register
        if ((opcode & 0xFF00) == 0x9800) {
            uint8_t io_offset = static_cast<uint8_t>((opcode >> 3) & 0x1F);
            uint8_t bit_index = static_cast<uint8_t>(opcode & 0x07);
            emit_flush_cycles(buf, block_cycles);
            JIT_CALL_3ARG(&jit_cbi, static_cast<int32_t>(io_offset), static_cast<int32_t>(bit_index));
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // SBIS (0x9B00-0x9BFF): Skip if Bit in I/O Register Set
        if ((opcode & 0xFF00) == 0x9B00) {
            if (pc + 1 >= flash_size_) return 0;
            uint8_t io_offset = static_cast<uint8_t>((opcode >> 3) & 0x1F);
            uint8_t bit_index = static_cast<uint8_t>(opcode & 0x07);
            uint16_t data_addr = static_cast<uint16_t>(io_base_ + io_offset);
            bool next_2word = is_2word_instruction(flash_[pc + 1], is_avr8l_);
            emit_flush_cycles(buf, block_cycles);
            JIT_CALL_2ARG(&jit_read_data, static_cast<int32_t>(data_addr));
            buf.test8_imm(Reg8::al, static_cast<uint8_t>(1u << bit_index));
            auto taken = buf.jnz_forward(); // JNZ if bit SET → skip taken
            buf.add_membase_imm32(Reg64::r14, 80, 1); // NOT TAKEN: 1 cycle
            emit_set_pc(buf, pc + 1); // NOT TAKEN: advance PC past skip
            auto done = buf.jmp_forward();  // NOT TAKEN: jump over taken path
            buf.patch_jnz(taken);
            // TAKEN path: full skip cost (2 cycles for 1-word, 3 cycles for 2-word)
            emit_set_pc(buf, pc + 1 + (next_2word ? 2u : 1u));
            buf.add_membase_imm32(Reg64::r14, 80, next_2word ? 3u : 2u);
            buf.sub_membase_imm32(Reg64::r14, 72, 1);
            if (skip_patch_out) *skip_patch_out = buf.jmp_forward(); // skip next instr(s)
            buf.patch_jump(done);
            return 1;
        }

        // SBIC (0x9900-0x99FF): Skip if Bit in I/O Register Clear
        if ((opcode & 0xFF00) == 0x9900) {
            if (pc + 1 >= flash_size_) return 0;
            uint8_t io_offset = static_cast<uint8_t>((opcode >> 3) & 0x1F);
            uint8_t bit_index = static_cast<uint8_t>(opcode & 0x07);
            uint16_t data_addr = static_cast<uint16_t>(io_base_ + io_offset);
            bool next_2word = is_2word_instruction(flash_[pc + 1], is_avr8l_);
            emit_flush_cycles(buf, block_cycles);
            JIT_CALL_2ARG(&jit_read_data, static_cast<int32_t>(data_addr));
            buf.test8_imm(Reg8::al, static_cast<uint8_t>(1u << bit_index));
            auto taken = buf.jz_forward();  // JZ if bit CLEAR → skip taken
            buf.add_membase_imm32(Reg64::r14, 80, 1); // NOT TAKEN: 1 cycle
            emit_set_pc(buf, pc + 1); // NOT TAKEN: advance PC past skip
            auto done = buf.jmp_forward();  // NOT TAKEN: jump over taken path
            buf.patch_jz(taken);
            // TAKEN path: full skip cost (2 cycles for 1-word, 3 cycles for 2-word)
            emit_set_pc(buf, pc + 1 + (next_2word ? 2u : 1u));
            buf.add_membase_imm32(Reg64::r14, 80, next_2word ? 3u : 2u);
            buf.sub_membase_imm32(Reg64::r14, 72, 1);
            if (skip_patch_out) *skip_patch_out = buf.jmp_forward();
            buf.patch_jump(done);
            return 1;
        }

        // MUL (0x9C00-0x9FFF): Multiply Rd × Rr → R1:R0
        if ((opcode & 0xFC00) == 0x9C00) {
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            uint8_t rr = static_cast<uint8_t>((opcode & 0x0F) | ((opcode >> 5) & 0x10));
            JIT_CALL_3ARG(&jit_mul, static_cast<int32_t>(rd), static_cast<int32_t>(rr));
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // ADIW (0x9600-0x97FF): Add Immediate to Word
        if ((opcode & 0xFF00) == 0x9600) {
            uint8_t pair = static_cast<uint8_t>((opcode >> 4) & 0x03);
            uint8_t imm = static_cast<uint8_t>(((opcode >> 2) & 0x30) | (opcode & 0x0F));
            JIT_CALL_3ARG(&jit_adiw, static_cast<int32_t>(pair), static_cast<int32_t>(imm));
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        // SBIW (0x9700-0x97FF): Subtract Immediate from Word
        if ((opcode & 0xFF00) == 0x9700) {
            uint8_t pair = static_cast<uint8_t>((opcode >> 4) & 0x03);
            uint8_t imm = static_cast<uint8_t>(((opcode >> 2) & 0x30) | (opcode & 0x0F));
            JIT_CALL_3ARG(&jit_sbiw, static_cast<int32_t>(pair), static_cast<int32_t>(imm));
            buf.add_membase_imm32(Reg64::r14, 80, 1);
            emit_set_pc(buf, pc + 1);
            return 1;
        }

        return 0;
    }

    case 0xC000: { // RJMP
        if ((opcode & 0xF000) != 0xC000) return 0;
        int16_t disp = static_cast<int16_t>(opcode & 0x0FFF);
        if (disp & 0x0800) disp |= 0xF000;
        uint32_t target = wrap_pc(static_cast<int64_t>(pc) + 1 + static_cast<int64_t>(disp), flash_size_);
        buf.add_membase_imm32(Reg64::r14, 80, 1);
        emit_set_pc(buf, target);
        block_ended = true;
        return 1;
    }

    case 0xD000: { // RCALL
        if (flash_size_ > 65536U) return 0; // 22-bit PC fallback to interpreter
        int16_t disp = static_cast<int16_t>(opcode & 0x0FFF);
        if (disp & 0x0800) disp |= 0xF000;
        uint32_t return_pc = pc + 1;
        emit_flush_cycles(buf, block_cycles);
        // Push return address on stack
        JIT_CALL_2ARG(&jit_rcall, static_cast<int64_t>(return_pc));
        buf.add_membase_imm32(Reg64::r14, 80, 2);
        // Set PC to target
        uint32_t target = wrap_pc(static_cast<int64_t>(return_pc) + static_cast<int64_t>(disp), flash_size_);
        emit_set_pc(buf, target);
        block_ended = true;
        return 1;
    }

    case 0xE000: { // LDI Rd, K
        uint8_t rd = reg4_high(opcode);
        uint8_t imm = imm8_ldi(opcode);
        buf.mov_membase_imm8(Reg64::r14, rd, imm);
        emit_set_pc(buf, pc + 1);
        return 1;
    }

    case 0xF000: {
        // BRBS (0xF000-0xF3FF) / BRBC (0xF400-0xF7FF)
        // AVR encoding: 1111 0skk kkkk kbbb
        //   s = 0 for BRBS (branch if bit SET), s = 1 for BRBC (branch if bit CLEAR)
        //   kkkkkkk = 7-bit signed displacement, bbb = SREG bit number
        if ((opcode & 0xFC00) == 0xF000) { // BRBS — branch if bit SET
            uint8_t bit = static_cast<uint8_t>(opcode & 0x07);
            int8_t disp = static_cast<int8_t>((opcode >> 3) & 0x7F);
            if (disp & 0x40) disp |= static_cast<int8_t>(0x80);
            uint32_t target = wrap_pc(static_cast<int64_t>(pc) + 1 + static_cast<int64_t>(disp), flash_size_);

            buf.movzx_membase(Reg64::rax, Reg64::r14, 38);
            buf.test8_imm(Reg8::al, static_cast<uint8_t>(1 << bit));
            auto skip_label = buf.jnz_forward(); // JNZ if bit SET → branch taken
            emit_set_pc(buf, pc + 1);            // not taken
            auto done_label = buf.jmp_forward();
            buf.patch_jnz(skip_label);
            emit_set_pc(buf, target);            // taken
            buf.add_membase_imm32(Reg64::r14, 80, 1); // taken: +1 extra cycle
            buf.patch_jump(done_label);
            block_ended = true;
            return 1;
        }
        if ((opcode & 0xFC00) == 0xF400) { // BRBC — branch if bit CLEAR
            uint8_t bit = static_cast<uint8_t>(opcode & 0x07);
            int8_t disp = static_cast<int8_t>((opcode >> 3) & 0x7F);
            if (disp & 0x40) disp |= static_cast<int8_t>(0x80);
            uint32_t target = wrap_pc(static_cast<int64_t>(pc) + 1 + static_cast<int64_t>(disp), flash_size_);

            buf.movzx_membase(Reg64::rax, Reg64::r14, 38);
            buf.test8_imm(Reg8::al, static_cast<uint8_t>(1 << bit));
            auto skip_label = buf.jz_forward();  // JZ if bit CLEAR → branch taken
            emit_set_pc(buf, pc + 1);            // not taken
            auto done_label = buf.jmp_forward();
            buf.patch_jz(skip_label);
            emit_set_pc(buf, target);            // taken
            buf.add_membase_imm32(Reg64::r14, 80, 1); // taken: +1 extra cycle
            buf.patch_jump(done_label);
            block_ended = true;
            return 1;
        }
        // SBRC: (opcode & 0xFE08) == 0xFC00 — skip if bit CLEAR in register
        if ((opcode & 0xFE08) == 0xFC00) {
            if (pc + 1 >= flash_size_) return 0;
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            uint8_t bit = static_cast<uint8_t>(opcode & 0x07);
            bool next_2word = is_2word_instruction(flash_[pc + 1], is_avr8l_);
            emit_flush_cycles(buf, block_cycles);
            buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
            buf.test8_imm(Reg8::al, static_cast<uint8_t>(1 << bit));
            auto taken = buf.jz_forward();  // JZ if bit CLEAR → skip taken
            buf.add_membase_imm32(Reg64::r14, 80, 1); // NOT TAKEN: 1 cycle
            emit_set_pc(buf, pc + 1); // NOT TAKEN: advance PC past skip
            auto done = buf.jmp_forward();  // NOT TAKEN: jump over taken path
            buf.patch_jz(taken);
            // TAKEN path: full skip cost (2 cycles for 1-word, 3 cycles for 2-word)
            emit_set_pc(buf, pc + 1 + (next_2word ? 2u : 1u));
            buf.add_membase_imm32(Reg64::r14, 80, next_2word ? 3u : 2u);
            buf.sub_membase_imm32(Reg64::r14, 72, 1);
            if (skip_patch_out) *skip_patch_out = buf.jmp_forward();
            buf.patch_jump(done);
            return 1;
        }
        // SBRS: (opcode & 0xFE08) == 0xFE00 — skip if bit SET in register
        if ((opcode & 0xFE08) == 0xFE00) {
            if (pc + 1 >= flash_size_) return 0;
            uint8_t rd = static_cast<uint8_t>((opcode >> 4) & 0x1F);
            uint8_t bit = static_cast<uint8_t>(opcode & 0x07);
            bool next_2word = is_2word_instruction(flash_[pc + 1], is_avr8l_);
            emit_flush_cycles(buf, block_cycles);
            buf.movzx_membase(Reg64::rax, Reg64::r14, rd);
            buf.test8_imm(Reg8::al, static_cast<uint8_t>(1 << bit));
            auto taken = buf.jnz_forward(); // JNZ if bit SET → skip taken
            buf.add_membase_imm32(Reg64::r14, 80, 1); // NOT TAKEN: 1 cycle
            emit_set_pc(buf, pc + 1); // NOT TAKEN: advance PC past skip
            auto done = buf.jmp_forward();  // NOT TAKEN: jump over taken path
            buf.patch_jnz(taken);
            // TAKEN path: full skip cost (2 cycles for 1-word, 3 cycles for 2-word)
            emit_set_pc(buf, pc + 1 + (next_2word ? 2u : 1u));
            buf.add_membase_imm32(Reg64::r14, 80, next_2word ? 3u : 2u);
            buf.sub_membase_imm32(Reg64::r14, 72, 1);
            if (skip_patch_out) *skip_patch_out = buf.jmp_forward();
            buf.patch_jump(done);
            return 1;
        }
        return 0;
    }

    default:
        return 0;
    }
}

// ---------------------------------------------------------------------------
// translate: build a basic block starting at start_pc
// ---------------------------------------------------------------------------
bool AvrJit::translate(uint32_t start_pc, const u16* flash, uint32_t flash_size,
                       u16 sreg_address, u16 io_base, u16 spmcsr_address) {
    flash_ = flash;
    flash_size_ = flash_size;
    sreg_address_ = sreg_address;
    io_base_ = io_base;
    spmcsr_address_ = spmcsr_address;
    translate_count_++;
    CodeBuffer buf;

    // Prologue
    buf.push(Reg64::r14);            // save r14 (callee-saved) + realign stack to 16 bytes
#ifdef _WIN32
    buf.mov(Reg64::r14, Reg64::rcx); // R14 = JitState* (first argument, Windows)
#else
    buf.mov(Reg64::r14, Reg64::rdi); // R14 = JitState* (first argument, SysV)
#endif

    uint32_t pc = start_pc;
    uint64_t block_cycles = 0;
    bool block_ended = false;
    uint32_t insn_count = 0;
    CodeBuffer::Label pending_skip_patch;
    bool has_pending_skip = false;
    constexpr uint32_t MAX_INSTRUCTIONS = 256;

    // Record block start for backward branch inlining
    block_start_pc_ = start_pc;
    block_start_offset_ = buf.size();
    std::vector<CodeBuffer::Label> loop_yield_patches;
    std::vector<EarlyExitPatch> early_exits;

    while (pc < flash_size && !block_ended && insn_count < MAX_INSTRUCTIONS) {
        u16 opcode = flash[pc];

        // Detect backward conditional branch to block start → inline as native loop
        if (!has_pending_skip && insn_count > 0 && ((opcode & 0xFC00) == 0xF000 || (opcode & 0xFC00) == 0xF400)) {
            bool is_brbc = (opcode & 0xFC00) == 0xF400;
            uint8_t bit = static_cast<uint8_t>(opcode & 0x07);
            int8_t disp = static_cast<int8_t>((opcode >> 3) & 0x7F);
            if (disp & 0x40) disp |= static_cast<int8_t>(0x80);
            uint32_t target = wrap_pc(static_cast<int64_t>(pc) + 1 + static_cast<int64_t>(disp), flash_size_);
            if (target == block_start_pc_) {
                // Emit inline loop: test SREG bit, loop back if condition true
                // block_cycles/insn_count do not include this branch instruction yet
                uint32_t loop_cycles = static_cast<uint32_t>(block_cycles + 2);  // base + taken extra
                uint32_t loop_insns = static_cast<uint32_t>(insn_count + 1);
                buf.movzx_membase(Reg64::rax, Reg64::r14, 38);
                buf.test8_imm(Reg8::al, static_cast<uint8_t>(1 << bit));
                // Loop exit conditions:
                // - BRBC loops back if bit is CLEAR (ZF=1). So it must exit loop if bit is SET (ZF=0), using jnz.
                // - BRBS loops back if bit is SET (ZF=0). So it must exit loop if bit is CLEAR (ZF=1), using jz.
                // Failure to invert the exit check leads to severe loop inversion and CPU hangs.
                CodeBuffer::Label exit_label;
                if (is_brbc) {
                    exit_label = buf.jnz_forward();  // exit loop if condition false (bit SET -> ZF=0)
                } else {
                    exit_label = buf.jz_forward();   // exit loop if condition false (bit CLEAR -> ZF=1)
                }

                // Taken: accumulate cycles & instruction count for this iteration
                buf.add_membase_imm32(Reg64::r14, 80, loop_cycles);
                buf.add_membase_imm32(Reg64::r14, 72, loop_insns);

                // Check cycle budget / interrupt slice limit so inlined loops cannot
                // starve interrupts or overshoot cycle_budget.
                buf.mov_load_reg(Reg64::rax, Reg64::r14, 80); // jit_block_cycles
                buf.mov_load_reg(Reg64::rcx, Reg64::r14, 88); // jit_synced_cycles
                buf.sub(Reg64::rax, Reg64::rcx);              // unsynced cycles
                buf.mov_load_reg(Reg64::rcx, Reg64::r14, 40); // cycles
                buf.add(Reg64::rax, Reg64::rcx);              // total cycles
                buf.cmp_membase(Reg64::rax, Reg64::r14, 96);  // cycle_budget_limit
                loop_yield_patches.push_back(buf.jae_forward());

                // Backward branch selector:
                // If target fits in a signed 8-bit offset (rel8: [-128, 127]), use fast jmp_rel8 (size 2).
                // Otherwise, fall back to jmp_rel32 (size 5) to avoid out-of-range displacement overflow crashes.
                int32_t offset = static_cast<int32_t>(block_start_offset_ - buf.size());
                int32_t rel8 = offset - 2;
                if (rel8 >= -128 && rel8 <= 127) {
                    buf.jmp_rel8(static_cast<int8_t>(rel8));
                } else {
                    buf.jmp_rel32(offset - 5);
                }

                if (is_brbc) {
                    buf.patch_jnz(exit_label);
                } else {
                    buf.patch_jz(exit_label);
                }
                // Not taken: body cycles + 1 cycle for the branch, account for exit-iteration instructions
                buf.add_membase_imm32(Reg64::r14, 80, static_cast<uint32_t>(block_cycles + 1));
                buf.add_membase_imm32(Reg64::r14, 72, loop_insns);
                emit_set_pc(buf, pc + 1);

                // Reset accumulators — post-loop instructions start fresh
                block_cycles = 0;
                insn_count = 0;
                pc += 1;
                continue;
            }
        }

        CodeBuffer::Label skip_patch_out;
        uint32_t words = translate_instruction(buf, opcode, pc, block_ended,
                                               block_cycles, insn_count,
                                               early_exits, &skip_patch_out);
        if (words == 0) {
            break;
        }
        const bool is_skip_insn = (skip_patch_out.resolved || skip_patch_out.patch_offset > 0);
        // If a previous skip patch is pending, flush this skipped instruction's own
        // base cycle BEFORE patching the skip target so the TAKEN path never receives it.
        if (has_pending_skip) {
            if (!is_skip_insn) {
                block_cycles += 1;
                emit_flush_cycles(buf, block_cycles);
            }
            buf.patch_jump(pending_skip_patch);
            has_pending_skip = false;
        } else if (!is_skip_insn) {
            block_cycles += 1;
        }
        pc += words;
        insn_count++;
        // Store new skip patch from this instruction (e.g. SBIS/SBIC/SBRC/SBRS)
        if (is_skip_insn) {
            pending_skip_patch = skip_patch_out;
            has_pending_skip = true;
        }
    }

    if (insn_count == 0 && loop_yield_patches.empty()) return false;

    // If a skip patch is still pending (block ended early before the skip target),
    // patch it BEFORE cycle/instruction accounting. Both NOT TAKEN (+1) and TAKEN (+2/+3)
    // already added their cycles to [r14+80]; only cancel the TAKEN path's -1 insn adjustment.
    if (has_pending_skip) {
        auto skip_done = buf.jmp_forward();
        buf.patch_jump(pending_skip_patch);
        buf.add_membase_imm32(Reg64::r14, 72, 1);
        buf.patch_jump(skip_done);
        has_pending_skip = false;
    }

    // Epilogue: add base cycles, sync pending cycles to peripherals, update instructions_executed
    if (block_cycles > 0)
        buf.add_membase_imm32(Reg64::r14, 80, static_cast<uint32_t>(block_cycles));
    JIT_CALL_2ARG(&jit_block_end_tick, static_cast<int32_t>(insn_count));

    buf.pop(Reg64::r14); // restore r14
    buf.ret();

    // Cold yield stub for inlined backward loops that hit cycle_budget_limit.
    // Instructions and cycles for the taken iteration were already accumulated.
    if (!loop_yield_patches.empty()) {
        for (auto& lbl : loop_yield_patches) {
            buf.patch_jae(lbl);
        }
        emit_set_pc(buf, block_start_pc_);
        JIT_CALL_2ARG(&jit_block_end_tick, 0);
        buf.pop(Reg64::r14);
        buf.ret();
    }

    // Cold early-exit stubs (e.g. dynamic STD targeting SREG with I=1 or SPMCSR).
    // The STD already flushed prior cycles and added +1 extra cycle; add +1 base cycle here.
    for (auto& ee : early_exits) {
        buf.patch_jnz(ee.label);
        buf.add_membase_imm32(Reg64::r14, 80, 1);
        JIT_CALL_2ARG(&jit_block_end_tick, static_cast<int32_t>(ee.insn_count));
        buf.pop(Reg64::r14);
        buf.ret();
    }

    // Emit into W^X-compliant executable slab arena
    size_t code_size = buf.size();
    bool owns_code = false;
    void* exec_mem = emit_to_arena(buf.data(), code_size, owns_code);
    if (!exec_mem) return false;

    JitBlock block;
    block.start_pc = start_pc;
    block.end_pc = pc;
    block.total_cycles = block_cycles;
    block.code = exec_mem;
    block.code_size = code_size;
    block.owns_code = owns_code;

    auto& slot = cache_.blocks[start_pc];
    slot = std::move(block);
    if (start_pc >= blocks_by_pc_.size()) {
        blocks_by_pc_.resize(std::max<size_t>(flash_size, start_pc + 1), nullptr);
    }
    blocks_by_pc_[start_pc] = &slot;
    return true;
}

// ---------------------------------------------------------------------------
// execute_block: run a pre-looked-up cached block (zero hash lookups)
// ---------------------------------------------------------------------------
void AvrJit::execute_block(JitBlock* block, JitState* state) {
    if (!block) return;
    execute_count_++;
    uint64_t cycles_before = state->cycles;

    executing_ = true;
    block->func()(state);
    executing_ = false;

    execute_cycles_ += state->cycles - cycles_before;

    if (pending_invalidate_) {
        pending_invalidate_ = false;
        invalidate_all();
    }
}

// ---------------------------------------------------------------------------
// execute: run a cached block
// ---------------------------------------------------------------------------
void AvrJit::execute(uint32_t start_pc, JitState* state) {
    JitBlock* block = lookup_block(start_pc);
    if (!block) {
        auto it = cache_.blocks.find(start_pc);
        if (it == cache_.blocks.end()) return;
        block = &it->second;
    }
    execute_block(block, state);
}

} // namespace vioavr::core::jit
