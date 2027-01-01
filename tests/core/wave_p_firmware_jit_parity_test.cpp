#include "doctest.h"

#ifdef VIOAVR_HAVE_JIT

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "vioavr/core/adc.hpp"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/avr_jit.hpp"
#include "vioavr/core/device.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/devices/avr128da28.hpp"
#include "vioavr/core/devices/xmega/atxmega128a1u.hpp"
#include "vioavr/core/eeprom.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/sigrow.hpp"
#include "vioavr/core/spi.hpp"
#include "vioavr/core/uart.hpp"

namespace {

using namespace vioavr::core;

// ============================================================================
// Portable AVR instruction encoders (zero external toolchain dependency)
// ============================================================================
constexpr u16 enc_nop() { return 0x0000U; }
constexpr u16 enc_wdr() { return 0x95A8U; }
constexpr u16 enc_sei() { return 0x9478U; }
constexpr u16 enc_cli() { return 0x94F8U; }
constexpr u16 enc_ret() { return 0x9508U; }
constexpr u16 enc_reti() { return 0x9518U; }
constexpr u16 enc_ijmp() { return 0x9409U; }
constexpr u16 enc_icall() { return 0x9509U; }

constexpr u16 enc_ldi(u8 rd, u8 k) {
    return static_cast<u16>(0xE000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_mov(u8 rd, u8 rr) {
    return static_cast<u16>(0x2C00U | ((rr & 0x10U) << 5U) | ((rd & 0x1FU) << 4U) | (rr & 0x0FU));
}
constexpr u16 enc_movw(u8 rd_even, u8 rr_even) {
    return static_cast<u16>(0x0100U | ((rd_even / 2U) << 4U) | (rr_even / 2U));
}
constexpr u16 enc_add(u8 rd, u8 rr) {
    return static_cast<u16>(0x0C00U | ((rr & 0x10U) << 5U) | ((rd & 0x1FU) << 4U) | (rr & 0x0FU));
}
constexpr u16 enc_adc(u8 rd, u8 rr) {
    return static_cast<u16>(0x1C00U | ((rr & 0x10U) << 5U) | ((rd & 0x1FU) << 4U) | (rr & 0x0FU));
}
constexpr u16 enc_subi(u8 rd, u8 k) {
    return static_cast<u16>(0x5000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_eor(u8 rd, u8 rr) {
    return static_cast<u16>(0x2400U | ((rr & 0x10U) << 5U) | ((rd & 0x1FU) << 4U) | (rr & 0x0FU));
}
constexpr u16 enc_or(u8 rd, u8 rr) {
    return static_cast<u16>(0x2800U | ((rr & 0x10U) << 5U) | ((rd & 0x1FU) << 4U) | (rr & 0x0FU));
}
constexpr u16 enc_ori(u8 rd, u8 k) {
    return static_cast<u16>(0x6000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_andi(u8 rd, u8 k) {
    return static_cast<u16>(0x7000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_inc(u8 rd) { return static_cast<u16>(0x9403U | ((rd & 0x1FU) << 4U)); }
constexpr u16 enc_dec(u8 rd) { return static_cast<u16>(0x940AU | ((rd & 0x1FU) << 4U)); }
constexpr u16 enc_lsr(u8 rd) { return static_cast<u16>(0x9406U | ((rd & 0x1FU) << 4U)); }
constexpr u16 enc_ror(u8 rd) { return static_cast<u16>(0x9407U | ((rd & 0x1FU) << 4U)); }
constexpr u16 enc_cpi(u8 rd, u8 k) {
    return static_cast<u16>(0x3000U | ((k & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (k & 0x0FU));
}
constexpr u16 enc_cpse(u8 rd, u8 rr) {
    return static_cast<u16>(0x1000U | ((rr & 0x10U) << 5U) | ((rd & 0x1FU) << 4U) | (rr & 0x0FU));
}
constexpr u16 enc_mul(u8 rd, u8 rr) {
    return static_cast<u16>(0x9C00U | ((rr & 0x10U) << 5U) | ((rd & 0x1FU) << 4U) | (rr & 0x0FU));
}
constexpr u16 enc_muls(u8 rd, u8 rr) {
    return static_cast<u16>(0x0200U | (((rd - 16U) & 0x0FU) << 4U) | ((rr - 16U) & 0x0FU));
}
constexpr u16 enc_fmul(u8 rd, u8 rr) {
    return static_cast<u16>(0x0308U | (((rd - 16U) & 0x07U) << 4U) | ((rr - 16U) & 0x07U));
}
constexpr u16 enc_adiw(u8 pair_idx, u8 k) {
    return static_cast<u16>(0x9600U | ((k & 0x30U) << 2U) | ((pair_idx & 0x03U) << 4U) | (k & 0x0FU));
}

constexpr u16 enc_in(u8 rd, u8 io) {
    return static_cast<u16>(0xB000U | ((io & 0x30U) << 5U) | ((rd & 0x1FU) << 4U) | (io & 0x0FU));
}
constexpr u16 enc_out(u8 rr, u8 io) {
    return static_cast<u16>(0xB800U | ((io & 0x30U) << 5U) | ((rr & 0x1FU) << 4U) | (io & 0x0FU));
}
constexpr u16 enc_sbi(u8 io, u8 bit) {
    return static_cast<u16>(0x9A00U | ((io & 0x1FU) << 3U) | (bit & 0x07U));
}
constexpr u16 enc_sbic(u8 io, u8 bit) {
    return static_cast<u16>(0x9900U | ((io & 0x1FU) << 3U) | (bit & 0x07U));
}
constexpr u16 enc_sbis(u8 io, u8 bit) {
    return static_cast<u16>(0x9B00U | ((io & 0x1FU) << 3U) | (bit & 0x07U));
}
constexpr u16 enc_sbrc(u8 rd, u8 bit) {
    return static_cast<u16>(0xFC00U | ((rd & 0x1FU) << 4U) | (bit & 0x07U));
}
constexpr u16 enc_sbrs(u8 rd, u8 bit) {
    return static_cast<u16>(0xFE00U | ((rd & 0x1FU) << 4U) | (bit & 0x07U));
}

constexpr u16 enc_push(u8 rr) { return static_cast<u16>(0x920FU | ((rr & 0x1FU) << 4U)); }
constexpr u16 enc_pop(u8 rd) { return static_cast<u16>(0x900FU | ((rd & 0x1FU) << 4U)); }

constexpr u16 enc_lpm_z_inc(u8 rd) { return static_cast<u16>(0x9005U | ((rd & 0x1FU) << 4U)); }
constexpr u16 enc_elpm_z_inc(u8 rd) { return static_cast<u16>(0x9007U | ((rd & 0x1FU) << 4U)); }

constexpr u16 enc_ld_z_inc(u8 rd) { return static_cast<u16>(0x9001U | ((rd & 0x1FU) << 4U)); }
constexpr u16 enc_st_z_inc(u8 rr) { return static_cast<u16>(0x9201U | ((rr & 0x1FU) << 4U)); }
constexpr u16 enc_st_z(u8 rr) { return static_cast<u16>(0x8200U | ((rr & 0x1FU) << 4U)); }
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

constexpr u16 enc_rjmp(int16_t disp) {
    return static_cast<u16>(0xC000U | (static_cast<u16>(disp) & 0x0FFFU));
}
constexpr u16 enc_rcall(int16_t disp) {
    return static_cast<u16>(0xD000U | (static_cast<u16>(disp) & 0x0FFFU));
}
constexpr u16 enc_brne(int8_t disp) {
    return static_cast<u16>(0xF401U | ((static_cast<u16>(disp) & 0x7FU) << 3U));
}
constexpr u16 enc_breq(int8_t disp) {
    return static_cast<u16>(0xF001U | ((static_cast<u16>(disp) & 0x7FU) << 3U));
}
constexpr u16 enc_brlo(int8_t disp) {
    return static_cast<u16>(0xF000U | ((static_cast<u16>(disp) & 0x7FU) << 3U));
}

inline void emit_lds(std::vector<u16>& code, u8 rd, u16 addr) {
    code.push_back(static_cast<u16>(0x9000U | ((rd & 0x1FU) << 4U)));
    code.push_back(addr);
}
inline void emit_sts(std::vector<u16>& code, u16 addr, u8 rr) {
    code.push_back(static_cast<u16>(0x9200U | ((rr & 0x1FU) << 4U)));
    code.push_back(addr);
}
inline void emit_sts_imm(std::vector<u16>& code, u16 addr, u8 imm, u8 tmp = 16U) {
    code.push_back(enc_ldi(tmp, imm));
    emit_sts(code, addr, tmp);
}
inline void emit_out_imm(std::vector<u16>& code, u8 io, u8 imm, u8 tmp = 16U) {
    code.push_back(enc_ldi(tmp, imm));
    code.push_back(enc_out(tmp, io));
}

inline void patch_rjmp(std::vector<u16>& code, size_t at, size_t target) {
    const int16_t disp = static_cast<int16_t>(static_cast<int64_t>(target) - static_cast<int64_t>(at) - 1);
    code[at] = enc_rjmp(disp);
}
inline void patch_brne(std::vector<u16>& code, size_t at, size_t target) {
    const int8_t disp = static_cast<int8_t>(static_cast<int64_t>(target) - static_cast<int64_t>(at) - 1);
    code[at] = enc_brne(disp);
}
inline void patch_breq(std::vector<u16>& code, size_t at, size_t target) {
    const int8_t disp = static_cast<int8_t>(static_cast<int64_t>(target) - static_cast<int64_t>(at) - 1);
    code[at] = enc_breq(disp);
}
inline void patch_brlo(std::vector<u16>& code, size_t at, size_t target) {
    const int8_t disp = static_cast<int8_t>(static_cast<int64_t>(target) - static_cast<int64_t>(at) - 1);
    code[at] = enc_brlo(disp);
}

struct ParitySnapshot {
    std::array<u8, 32> gpr{};
    u8 sreg{};
    u16 sp{};
    u32 pc{};
    u64 cycles{};
    u64 instructions{};
    u64 jit_execs{};
    std::vector<u8> sram;
    std::vector<u8> eeprom;
    std::vector<u8> uart_tx;
    u8 portb{};
    u8 spi_last_tx{};
    u8 rampz{};
    std::vector<u8> user_row;
};

void check_full_parity(const ParitySnapshot& interp, const ParitySnapshot& jit, const std::string& label, bool expect_jit = true) {
    INFO("Workload: " << label);
    if (expect_jit) {
        CHECK(jit.jit_execs > 0U);
    } else {
        CHECK(jit.jit_execs == 0U);
    }
    CHECK(jit.cycles == interp.cycles);
    CHECK(jit.instructions == interp.instructions);
    CHECK(jit.pc == interp.pc);
    CHECK(jit.sp == interp.sp);
    CHECK(jit.sreg == interp.sreg);
    for (size_t r = 0; r < 32U; ++r) {
        INFO("r" << r);
        CHECK(jit.gpr[r] == interp.gpr[r]);
    }
    REQUIRE(jit.sram.size() == interp.sram.size());
    for (size_t i = 0; i < interp.sram.size(); ++i) {
        INFO("sram[+" << i << "]");
        CHECK(jit.sram[i] == interp.sram[i]);
    }
    REQUIRE(jit.eeprom.size() == interp.eeprom.size());
    for (size_t i = 0; i < interp.eeprom.size(); ++i) {
        INFO("eeprom[+" << i << "]");
        CHECK(jit.eeprom[i] == interp.eeprom[i]);
    }
    REQUIRE(jit.uart_tx.size() == interp.uart_tx.size());
    for (size_t i = 0; i < interp.uart_tx.size(); ++i) {
        INFO("uart_tx[" << i << "]");
        CHECK(jit.uart_tx[i] == interp.uart_tx[i]);
    }
    CHECK(jit.portb == interp.portb);
    CHECK(jit.spi_last_tx == interp.spi_last_tx);
    CHECK(jit.rampz == interp.rampz);
    REQUIRE(jit.user_row.size() == interp.user_row.size());
    for (size_t i = 0; i < interp.user_row.size(); ++i) {
        INFO("user_row[+" << i << "]");
        CHECK(jit.user_row[i] == interp.user_row[i]);
    }
}

} // namespace

// ============================================================================
// Workload 1: ATmega328P Timer0 CTC ISR + PWM + GPIO + SEI/RETI latency
// ============================================================================
TEST_CASE("Wave P W1: ATmega328P Timer0 CTC ISR + GPIO + SEI/RETI parity") {
    const auto& dev = devices::atmega328p;
    const auto& t0 = dev.timers8[0];
    const auto& portb = dev.ports[0]; // PORTB (0x23/0x24/0x25)
    constexpr u16 kSplData = 0x5DU;
    constexpr u16 kSphData = 0x5EU;
    constexpr u16 kSregData = 0x5FU;
    constexpr u16 kRamEnd = 0x08FFU;
    constexpr u16 kSramBase = 0x0100U;
    constexpr u8 kTargetIsrs = 12U;

    std::vector<u16> code(dev.interrupt_vector_count * 2U, enc_nop());
    const size_t main_pos = code.size();

    // main:
    emit_out_imm(code, static_cast<u8>(kSplData - 0x20U), static_cast<u8>(kRamEnd & 0xFFU));
    emit_out_imm(code, static_cast<u8>(kSphData - 0x20U), static_cast<u8>((kRamEnd >> 8U) & 0xFFU));
    emit_out_imm(code, static_cast<u8>(portb.ddr_address - 0x20U), 0xFFU);
    emit_out_imm(code, static_cast<u8>(portb.port_address - 0x20U), 0x00U);

    // Clear SRAM counters
    code.push_back(enc_ldi(16U, 0x00U));
    emit_sts(code, kSramBase + 0U, 16U); // ISR count
    emit_sts(code, kSramBase + 1U, 16U); // ISR accumulator
    emit_sts(code, kSramBase + 2U, 16U); // main loop lo
    emit_sts(code, kSramBase + 3U, 16U); // main loop hi

    // Timer0 CTC + toggle OC0A (WGM01=1, COM0A0=1 -> 0x42), OCR0A=120, OCIE0A=1, prescaler=/1
    emit_sts_imm(code, t0.tccra_address, 0x42U);
    emit_sts_imm(code, t0.ocra_address, 120U);
    emit_sts_imm(code, t0.timsk_address, 0x02U); // OCIE0A
    emit_sts_imm(code, t0.tccrb_address, 0x01U);
    code.push_back(enc_sei());

    // Busy loop incrementing 16-bit counter at SRAM[0x0102..0x0103] until ISR count >= 12
    const size_t loop_pos = code.size();
    emit_lds(code, 18U, kSramBase + 2U);
    emit_lds(code, 19U, kSramBase + 3U);
    code.push_back(enc_ldi(20U, 1U));
    code.push_back(enc_add(18U, 20U));
    code.push_back(enc_ldi(20U, 0U));
    code.push_back(enc_adc(19U, 20U));
    emit_sts(code, kSramBase + 2U, 18U);
    emit_sts(code, kSramBase + 3U, 19U);
    emit_lds(code, 21U, kSramBase + 0U);
    code.push_back(enc_cpi(21U, kTargetIsrs));
    const size_t br_loop = code.size();
    code.push_back(enc_nop());
    patch_brlo(code, br_loop, loop_pos);

    // Disable Timer0 and halt
    code.push_back(enc_cli());
    emit_sts_imm(code, t0.tccrb_address, 0x00U);
    const size_t halt_pos = code.size();
    code.push_back(enc_rjmp(-1));
    patch_rjmp(code, halt_pos, halt_pos);

    // isr_oc0a:
    const size_t isr_pos = code.size();
    code.push_back(enc_push(16U));
    code.push_back(enc_in(16U, static_cast<u8>(kSregData - 0x20U)));
    code.push_back(enc_push(16U));
    code.push_back(enc_push(17U));

    emit_lds(code, 16U, kSramBase + 0U);
    code.push_back(enc_inc(16U));
    emit_sts(code, kSramBase + 0U, 16U);

    // Accumulate count * 3 into SRAM[0x0101]
    code.push_back(enc_ldi(17U, 3U));
    code.push_back(enc_mul(16U, 17U)); // r0 = low product
    emit_lds(code, 17U, kSramBase + 1U);
    code.push_back(enc_add(17U, 0U));
    emit_sts(code, kSramBase + 1U, 17U);

    // Toggle PORTB bit 5
    code.push_back(enc_in(16U, static_cast<u8>(portb.port_address - 0x20U)));
    code.push_back(enc_ldi(17U, 0x20U));
    code.push_back(enc_eor(16U, 17U));
    code.push_back(enc_out(16U, static_cast<u8>(portb.port_address - 0x20U)));

    code.push_back(enc_pop(17U));
    code.push_back(enc_pop(16U));
    code.push_back(enc_out(16U, static_cast<u8>(kSregData - 0x20U)));
    code.push_back(enc_pop(16U));
    code.push_back(enc_reti());

    // Patch vectors
    patch_rjmp(code, 0U, main_pos);
    patch_rjmp(code, t0.compare_a_vector_index * 2U, isr_pos);

    auto run = [&](bool jit_enabled) {
        Machine m(dev);
        m.cpu().enable_jit(jit_enabled);
        m.cpu().set_interrupt_check_interval(1U);
        m.bus().load_image(HexImage{.flash_words = code, .entry_word = 0U});
        m.run(2500U);
        const auto cs = m.cpu().snapshot();
        ParitySnapshot s;
        s.gpr = cs.gpr;
        s.sreg = cs.sreg;
        s.sp = cs.stack_pointer;
        s.pc = cs.program_counter;
        s.cycles = cs.cycles;
        s.instructions = cs.instructions_executed;
        s.jit_execs = m.cpu().jit_debug_stats().execute_count;
        s.sram.resize(16U);
        for (size_t i = 0; i < 16U; ++i) {
            s.sram[i] = m.bus().read_data(static_cast<u16>(kSramBase + i));
        }
        s.portb = m.bus().read_data(portb.port_address);
        return s;
    };

    const auto interp = run(false);
    const auto jit = run(true);
    CHECK(jit.jit_execs > 0U);
    CHECK(interp.sram[0] == kTargetIsrs);
    CHECK(jit.sram[0] == kTargetIsrs);
    CHECK(interp.sram[1] == static_cast<u8>(3U * (12U * 13U / 2U))); // 234
    CHECK(jit.sram[1] == interp.sram[1]);
    CHECK(interp.portb == 0x00U); // toggled 12 times (even)
    CHECK(jit.portb == interp.portb);
    CHECK(jit.pc == interp.pc);
    CHECK(jit.sp == interp.sp);
    CHECK(jit.sreg == interp.sreg);
    CHECK(jit.gpr[0] == interp.gpr[0]);
    CHECK(jit.gpr[1] == interp.gpr[1]);
    CHECK(jit.gpr[21] == interp.gpr[21]);
    // Basic-block JIT defers Timer0 IRQ until end of the 17-cycle SRAM-only loop block,
    // so main may execute up to 1 extra loop iteration before servicing the 12th ISR.
    CHECK(jit.sram[2] >= interp.sram[2]);
    CHECK(jit.sram[2] - interp.sram[2] <= 1U);
    CHECK(jit.sram[3] == interp.sram[3]);
    CHECK(jit.cycles >= interp.cycles);
    CHECK(jit.cycles - interp.cycles <= 1U);
}

// ============================================================================
// Workload 2: ATmega328P ADC + Moving Average + UART TX
// ============================================================================
TEST_CASE("Wave P W2: ATmega328P ADC + moving average + UART TX parity") {
    const auto& dev = devices::atmega328p;
    const auto& adc = dev.adcs[0];
    const auto& uart = dev.uarts[0];
    constexpr u16 kSramBase = 0x0110U;

    std::vector<u16> code;
    // Stack init
    emit_out_imm(code, 0x3DU, 0xFFU);
    emit_out_imm(code, 0x3EU, 0x08U);

    // Enable UART0 TX
    emit_sts_imm(code, uart.ubrrl_address, 0x00U); // fastest baud for quick E2E TX
    emit_sts_imm(code, uart.ubrrh_address, 0x00U);
    emit_sts_imm(code, uart.ucsrb_address, uart.txen_mask);

    // Initialize sum (r24:r25) = 0, ch (r22) = 0, Y-free store index via Z = 0x0110
    code.push_back(enc_ldi(24U, 0U));
    code.push_back(enc_ldi(25U, 0U));
    code.push_back(enc_ldi(22U, 0U));
    code.push_back(enc_ldi(30U, static_cast<u8>(kSramBase & 0xFFU)));
    code.push_back(enc_ldi(31U, static_cast<u8>((kSramBase >> 8U) & 0xFFU)));

    const size_t sample_loop = code.size();
    // ADMUX = REFS0 (0x40) | ch
    code.push_back(enc_mov(16U, 22U));
    code.push_back(enc_ori(16U, 0x40U));
    emit_sts(code, adc.admux_address, 16U);
    // ADCSRA = ADEN | ADSC
    emit_sts_imm(code, adc.adcsra_address, static_cast<u8>(adc.aden_mask | adc.adsc_mask));
    // Poll ADSC clear
    const size_t poll_adc = code.size();
    emit_lds(code, 16U, adc.adcsra_address);
    code.push_back(enc_andi(16U, adc.adsc_mask));
    const size_t br_poll_adc = code.size();
    code.push_back(enc_nop());
    patch_brne(code, br_poll_adc, poll_adc);

    // Read ADCL then ADCH
    emit_lds(code, 18U, adc.adcl_address);
    emit_lds(code, 19U, adc.adch_address);
    code.push_back(enc_st_z_inc(18U));
    code.push_back(enc_st_z_inc(19U));
    code.push_back(enc_add(24U, 18U));
    code.push_back(enc_adc(25U, 19U));

    code.push_back(enc_inc(22U));
    code.push_back(enc_cpi(22U, 4U));
    const size_t br_sample = code.size();
    code.push_back(enc_nop());
    patch_brne(code, br_sample, sample_loop);

    // Fixed-point average: (r25:r24) >>= 2
    code.push_back(enc_lsr(25U));
    code.push_back(enc_ror(24U));
    code.push_back(enc_lsr(25U));
    code.push_back(enc_ror(24U));
    emit_sts(code, kSramBase + 8U, 24U);
    emit_sts(code, kSramBase + 9U, 25U);

    // Transmit avg_lo, avg_hi, 0xA5 over UART0
    auto emit_uart_tx = [&](u8 reg) {
        const size_t wait_udre = code.size();
        emit_lds(code, 17U, uart.ucsra_address);
        code.push_back(enc_andi(17U, uart.udre_mask));
        const size_t br_udre = code.size();
        code.push_back(enc_nop());
        patch_breq(code, br_udre, wait_udre);
        emit_sts(code, uart.udr_address, reg);
    };
    emit_uart_tx(24U);
    emit_uart_tx(25U);
    code.push_back(enc_ldi(26U, 0xA5U));
    emit_uart_tx(26U);

    const size_t halt_pos = code.size();
    code.push_back(enc_rjmp(-1));
    patch_rjmp(code, halt_pos, halt_pos);

    auto run = [&](bool jit_enabled) {
        Machine m(dev);
        m.cpu().enable_jit(jit_enabled);
        auto adcs = m.peripherals_of_type<Adc>();
        REQUIRE(!adcs.empty());
        adcs[0]->set_vref(5.0);
        m.analog_signal_bank().set_voltage(0U, 1.0);
        m.analog_signal_bank().set_voltage(1U, 2.0);
        m.analog_signal_bank().set_voltage(2U, 3.0);
        m.analog_signal_bank().set_voltage(3U, 4.0);
        m.bus().load_image(HexImage{.flash_words = code, .entry_word = 0U});
        m.run(8000U);

        ParitySnapshot s;
        const auto cs = m.cpu().snapshot();
        s.gpr = cs.gpr;
        s.sreg = cs.sreg;
        s.sp = cs.stack_pointer;
        s.pc = cs.program_counter;
        s.cycles = cs.cycles;
        s.instructions = cs.instructions_executed;
        s.jit_execs = m.cpu().jit_debug_stats().execute_count;
        s.sram.resize(16U);
        for (size_t i = 0; i < 16U; ++i) {
            s.sram[i] = m.bus().read_data(static_cast<u16>(kSramBase + i));
        }
        auto uarts = m.peripherals_of_type<Uart>();
        if (!uarts.empty()) {
            while (uarts[0]->has_tx_byte()) {
                s.uart_tx.push_back(static_cast<u8>(uarts[0]->read_tx_byte() & 0xFFU));
            }
        }
        return s;
    };

    const auto interp = run(false);
    const auto jit = run(true);
    CHECK(interp.uart_tx.size() == 3U);
    const u16 avg = static_cast<u16>(interp.sram[8] | (static_cast<u16>(interp.sram[9]) << 8U));
    CHECK(avg == doctest::Approx(512).epsilon(2));
    CHECK(interp.uart_tx[2] == 0xA5U);
    check_full_parity(interp, jit, "W2 ADC + Moving Average + UART TX");
}

// ============================================================================
// Workload 3: ATmega328P SPI + EEPROM Read/Write + LPM Z+ Lookup Table
// ============================================================================
TEST_CASE("Wave P W3: ATmega328P SPI + EEPROM + LPM Z+ parity") {
    const auto& dev = devices::atmega328p;
    const auto& spi = dev.spis[0];
    const auto& ee = dev.eeproms[0];
    constexpr u16 kSramBase = 0x0120U;

    std::vector<u16> code;
    emit_out_imm(code, 0x3DU, 0xFFU);
    emit_out_imm(code, 0x3EU, 0x08U);

    // Enable SPI Master
    emit_sts_imm(code, spi.spcr_address, static_cast<u8>(spi.spe_mask | spi.mstr_mask));

    // Placeholder LDI Z to lookup table byte address (patched below)
    const size_t ldi_zl = code.size();
    code.push_back(enc_nop());
    const size_t ldi_zh = code.size();
    code.push_back(enc_nop());

    // Loop i = 0..3: read byte via LPM Z+, write to EEPROM[i]
    code.push_back(enc_ldi(22U, 0U));
    const size_t wr_loop = code.size();
    code.push_back(enc_lpm_z_inc(18U));
    emit_sts_imm(code, ee.eearh_address, 0x00U);
    emit_sts(code, ee.eearl_address, 22U);
    emit_sts(code, ee.eedr_address, 18U);
    constexpr u8 kEere = 0x01U;
    constexpr u8 kEepe = 0x02U;
    constexpr u8 kEempe = 0x04U;
    // EEMPE then EEPE
    emit_sts_imm(code, ee.eecr_address, kEempe);
    emit_sts_imm(code, ee.eecr_address, kEepe);
    // Poll EEPE clear
    const size_t poll_ee = code.size();
    emit_lds(code, 16U, ee.eecr_address);
    code.push_back(enc_andi(16U, kEepe));
    const size_t br_ee = code.size();
    code.push_back(enc_nop());
    patch_brne(code, br_ee, poll_ee);

    code.push_back(enc_inc(22U));
    code.push_back(enc_cpi(22U, 4U));
    const size_t br_wr = code.size();
    code.push_back(enc_nop());
    patch_brne(code, br_wr, wr_loop);

    // Read back EEPROM[0..3] -> SRAM[0x0120..0x0123] & shift over SPI -> SRAM[0x0124..0x0127]
    code.push_back(enc_ldi(30U, static_cast<u8>(kSramBase & 0xFFU)));
    code.push_back(enc_ldi(31U, static_cast<u8>((kSramBase >> 8U) & 0xFFU)));
    code.push_back(enc_ldi(22U, 0U));
    const size_t rd_loop = code.size();
    emit_sts(code, ee.eearl_address, 22U);
    emit_sts_imm(code, ee.eecr_address, kEere);
    emit_lds(code, 18U, ee.eedr_address);
    code.push_back(enc_st_z(18U));
    emit_sts(code, spi.spdr_address, 18U);
    const size_t poll_spi = code.size();
    emit_lds(code, 16U, spi.spsr_address);
    code.push_back(enc_andi(16U, spi.spif_mask));
    const size_t br_spi = code.size();
    code.push_back(enc_nop());
    patch_breq(code, br_spi, poll_spi);
    emit_lds(code, 19U, spi.spdr_address);
    code.push_back(enc_std_z(19U, 4U));
    code.push_back(enc_adiw(3U, 1U)); // Z += 1

    code.push_back(enc_inc(22U));
    code.push_back(enc_cpi(22U, 4U));
    const size_t br_rd = code.size();
    code.push_back(enc_nop());
    patch_brne(code, br_rd, rd_loop);

    const size_t halt_pos = code.size();
    code.push_back(enc_rjmp(-1));
    patch_rjmp(code, halt_pos, halt_pos);

    // Flash lookup table (4 bytes = 2 words, little-endian)
    const size_t table_word = code.size();
    code.push_back(0x3412U);
    code.push_back(0x7856U);
    const u16 table_byte_addr = static_cast<u16>(table_word * 2U);
    code[ldi_zl] = enc_ldi(30U, static_cast<u8>(table_byte_addr & 0xFFU));
    code[ldi_zh] = enc_ldi(31U, static_cast<u8>((table_byte_addr >> 8U) & 0xFFU));

    auto run = [&](bool jit_enabled) {
        Machine m(dev);
        m.cpu().enable_jit(jit_enabled);
        auto spis = m.peripherals_of_type<Spi>();
        REQUIRE(!spis.empty());
        spis[0]->inject_miso_byte(0xC3U);
        m.bus().load_image(HexImage{.flash_words = code, .entry_word = 0U});
        m.run(260000U);

        ParitySnapshot s;
        const auto cs = m.cpu().snapshot();
        s.gpr = cs.gpr;
        s.sreg = cs.sreg;
        s.sp = cs.stack_pointer;
        s.pc = cs.program_counter;
        s.cycles = cs.cycles;
        s.instructions = cs.instructions_executed;
        s.jit_execs = m.cpu().jit_debug_stats().execute_count;
        s.sram.resize(8U);
        for (size_t i = 0; i < 8U; ++i) {
            s.sram[i] = m.bus().read_data(static_cast<u16>(kSramBase + i));
        }
        auto eeproms = m.peripherals_of_type<Eeprom>();
        if (!eeproms.empty()) {
            s.eeprom.resize(4U);
            for (u8 i = 0; i < 4U; ++i) {
                eeproms[0]->write(ee.eearl_address, i);
                eeproms[0]->write(ee.eecr_address, 0x01U); // EERE
                s.eeprom[i] = eeproms[0]->read(ee.eedr_address);
            }
        }
        s.spi_last_tx = spis[0]->last_transmitted_byte();
        return s;
    };

    const auto interp = run(false);
    const auto jit = run(true);
    CHECK(interp.sram[0] == 0x12U);
    CHECK(interp.sram[1] == 0x34U);
    CHECK(interp.sram[2] == 0x56U);
    CHECK(interp.sram[3] == 0x78U);
    CHECK(interp.spi_last_tx == 0x78U);
    check_full_parity(interp, jit, "W3 SPI + EEPROM + LPM Z+");
}

// ============================================================================
// Workload 4: AVR-Dx avr128da28 UserRow + STS/LDS + TCA0 overflow ISR
// ============================================================================
TEST_CASE("Wave P W4: AVR-Dx avr128da28 UserRow + TCA0 OVF ISR parity") {
    const auto& dev = devices::avr128da28;
    const auto& tca = dev.timers_tca[0];
    constexpr u16 kSramBase = 0x4000U;
    constexpr u16 kUserRowBase = 0x1080U;
    constexpr u8 kTargetIsrs = 5U;

    std::vector<u16> code(dev.interrupt_vector_count * 2U, enc_nop());
    const size_t main_pos = code.size();

    emit_out_imm(code, 0x3DU, 0xFFU);
    emit_out_imm(code, 0x3EU, 0x4FU);

    // UserRow write/readback via STS/LDS
    for (u8 i = 0; i < 4U; ++i) {
        emit_sts_imm(code, static_cast<u16>(kUserRowBase + i), static_cast<u8>(0xA0U + i * 0x11U));
        emit_lds(code, 17U, static_cast<u16>(kUserRowBase + i));
        emit_sts(code, static_cast<u16>(kSramBase + i), 17U);
    }

    // Clear ISR counters
    code.push_back(enc_ldi(16U, 0x00U));
    emit_sts(code, kSramBase + 0x10U, 16U);
    emit_sts(code, kSramBase + 0x11U, 16U);

    // Configure TCA0: PER = 120, INTCTRL = OVF (0x01), CTRLA = ENABLE (0x01)
    emit_sts_imm(code, tca.period_address, 120U);
    emit_sts_imm(code, static_cast<u16>(tca.period_address + 1U), 0U);
    emit_sts_imm(code, tca.intctrl_address, 0x01U);
    emit_sts_imm(code, tca.ctrla_address, 0x01U);
    code.push_back(enc_sei());

    const size_t wait_pos = code.size();
    emit_lds(code, 20U, kSramBase + 0x10U);
    code.push_back(enc_cpi(20U, kTargetIsrs));
    const size_t br_wait = code.size();
    code.push_back(enc_nop());
    patch_brlo(code, br_wait, wait_pos);

    code.push_back(enc_cli());
    emit_sts_imm(code, tca.ctrla_address, 0x00U);
    const size_t halt_pos = code.size();
    code.push_back(enc_rjmp(-1));
    patch_rjmp(code, halt_pos, halt_pos);

    // TCA0 OVF ISR
    const size_t isr_pos = code.size();
    code.push_back(enc_push(16U));
    code.push_back(enc_in(16U, 0x3FU));
    code.push_back(enc_push(16U));
    code.push_back(enc_push(17U));
    // Clear OVF flag (W1C)
    emit_sts_imm(code, tca.intflags_address, 0x01U);
    emit_lds(code, 16U, kSramBase + 0x10U);
    code.push_back(enc_inc(16U));
    emit_sts(code, kSramBase + 0x10U, 16U);
    emit_lds(code, 17U, kSramBase + 0x11U);
    code.push_back(enc_ldi(16U, 0xFFU));
    code.push_back(enc_eor(17U, 16U));
    emit_sts(code, kSramBase + 0x11U, 17U);
    code.push_back(enc_pop(17U));
    code.push_back(enc_pop(16U));
    code.push_back(enc_out(16U, 0x3FU));
    code.push_back(enc_pop(16U));
    code.push_back(enc_reti());

    patch_rjmp(code, 0U, main_pos);
    patch_rjmp(code, tca.luf_ovf_vector_index * 2U, isr_pos);

    auto run = [&](bool jit_enabled) {
        Machine m(dev);
        m.cpu().enable_jit(jit_enabled);
        m.bus().load_image(HexImage{.flash_words = code, .entry_word = 0U});
        m.run(2000U);

        ParitySnapshot s;
        const auto cs = m.cpu().snapshot();
        s.gpr = cs.gpr;
        s.sreg = cs.sreg;
        s.sp = cs.stack_pointer;
        s.pc = cs.program_counter;
        s.cycles = cs.cycles;
        s.instructions = cs.instructions_executed;
        s.jit_execs = m.cpu().jit_debug_stats().execute_count;
        s.sram.resize(0x14U);
        for (size_t i = 0; i < 0x14U; ++i) {
            s.sram[i] = m.bus().read_data(static_cast<u16>(kSramBase + i));
        }
        s.user_row.resize(4U);
        for (size_t i = 0; i < 4U; ++i) {
            s.user_row[i] = m.bus().read_data(static_cast<u16>(kUserRowBase + i));
        }
        return s;
    };

    const auto interp = run(false);
    const auto jit = run(true);
    CHECK(interp.user_row[0] == 0xA0U);
    CHECK(interp.user_row[3] == 0xD3U);
    CHECK(interp.sram[0x10] == kTargetIsrs);
    CHECK(interp.sram[0x11] == 0xFFU); // toggled 5 times (odd)
    check_full_parity(interp, jit, "W4 AVR128DA28 UserRow + TCA0 OVF ISR", false);
}

// ============================================================================
// Workload 5: XMEGA atxmega128a1u PMIC multi-level interrupt + TC0 + RAMPZ/ELPM
// ============================================================================
TEST_CASE("Wave P W5: XMEGA atxmega128a1u PMIC + TC0 + RAMPZ/ELPM parity") {
    const auto& dev = devices::atxmega128a1u;
    const auto& tcc0 = dev.timers_tc[0];
    const auto& pmic = dev.cpu_ints[0];
    constexpr u16 kSramBase = 0x2000U;

    std::vector<u16> code(dev.interrupt_vector_count * 2U, enc_nop());
    const size_t main_pos = code.size();

    emit_out_imm(code, 0x3DU, 0xFFU);
    emit_out_imm(code, 0x3EU, 0x2FU);

    // Clear counters and trace index
    code.push_back(enc_ldi(16U, 0x00U));
    emit_sts(code, kSramBase + 0U, 16U); // OVF count
    emit_sts(code, kSramBase + 1U, 16U); // CCA count
    emit_sts(code, kSramBase + 2U, 16U); // trace idx

    // Set RAMPZ = 0 and ELPM Z+ from table
    emit_out_imm(code, static_cast<u8>(dev.rampz_address - 0x20U), 0x00U);
    const size_t ldi_zl = code.size();
    code.push_back(enc_nop());
    const size_t ldi_zh = code.size();
    code.push_back(enc_nop());
    code.push_back(enc_elpm_z_inc(23U));
    code.push_back(enc_elpm_z_inc(24U));
    emit_sts(code, kSramBase + 3U, 23U);
    emit_sts(code, kSramBase + 4U, 24U);

    // Enable PMIC HI | MED | LO
    emit_sts_imm(code, pmic.ctrla_address, 0x07U);

    // Configure TCC0: PER = 40, CCA = 20, OVF=LO (0x01), CCA=HI (0x03), CTRLA=DIV1 (0x01)
    emit_sts_imm(code, tcc0.period_address, 40U);
    emit_sts_imm(code, static_cast<u16>(tcc0.period_address + 1U), 0U);
    emit_sts_imm(code, tcc0.cca_address, 20U);
    emit_sts_imm(code, static_cast<u16>(tcc0.cca_address + 1U), 0U);
    emit_sts_imm(code, tcc0.intctrla_address, 0x01U);
    emit_sts_imm(code, tcc0.intctrlb_address, 0x03U);
    emit_sts_imm(code, tcc0.ctrla_address, 0x01U);
    code.push_back(enc_sei());

    const size_t wait_pos = code.size();
    emit_lds(code, 20U, kSramBase + 0U);
    code.push_back(enc_cpi(20U, 3U));
    const size_t br_wait = code.size();
    code.push_back(enc_nop());
    patch_brlo(code, br_wait, wait_pos);

    code.push_back(enc_cli());
    emit_sts_imm(code, tcc0.ctrla_address, 0x00U);
    const size_t halt_pos = code.size();
    code.push_back(enc_rjmp(-1));
    patch_rjmp(code, halt_pos, halt_pos);

    auto emit_tc_isr = [&](u8 flag_mask, u8 counter_off, u8 tag) {
        const size_t pos = code.size();
        code.push_back(enc_push(16U));
        code.push_back(enc_in(16U, 0x3FU));
        code.push_back(enc_push(16U));
        code.push_back(enc_push(17U));
        code.push_back(enc_push(30U));
        code.push_back(enc_push(31U));

        emit_sts_imm(code, tcc0.intflags_address, flag_mask);
        emit_lds(code, 16U, static_cast<u16>(kSramBase + counter_off));
        code.push_back(enc_inc(16U));
        emit_sts(code, static_cast<u16>(kSramBase + counter_off), 16U);

        emit_lds(code, 16U, kSramBase + 2U);
        code.push_back(enc_ldi(30U, static_cast<u8>((kSramBase + 0x10U) & 0xFFU)));
        code.push_back(enc_ldi(31U, static_cast<u8>(((kSramBase + 0x10U) >> 8U) & 0xFFU)));
        code.push_back(enc_add(30U, 16U));
        code.push_back(enc_ldi(17U, tag));
        code.push_back(enc_st_z(17U));
        code.push_back(enc_inc(16U));
        emit_sts(code, kSramBase + 2U, 16U);

        code.push_back(enc_pop(31U));
        code.push_back(enc_pop(30U));
        code.push_back(enc_pop(17U));
        code.push_back(enc_pop(16U));
        code.push_back(enc_out(16U, 0x3FU));
        code.push_back(enc_pop(16U));
        code.push_back(enc_reti());
        return pos;
    };

    const size_t ovf_isr = emit_tc_isr(0x01U, 0U, 0x01U);
    const size_t cca_isr = emit_tc_isr(0x10U, 1U, 0x02U);

    // Table for ELPM
    const size_t tbl_word = code.size();
    code.push_back(0xBE5AU);
    const u16 tbl_byte = static_cast<u16>(tbl_word * 2U);
    code[ldi_zl] = enc_ldi(30U, static_cast<u8>(tbl_byte & 0xFFU));
    code[ldi_zh] = enc_ldi(31U, static_cast<u8>((tbl_byte >> 8U) & 0xFFU));

    patch_rjmp(code, 0U, main_pos);
    patch_rjmp(code, tcc0.ovf_vector_index * 2U, ovf_isr);
    patch_rjmp(code, tcc0.cca_vector_index * 2U, cca_isr);

    auto run = [&](bool jit_enabled) {
        Machine m(dev);
        m.cpu().enable_jit(jit_enabled);
        m.bus().load_image(HexImage{.flash_words = code, .entry_word = 0U});
        m.run(4000U);

        ParitySnapshot s;
        const auto cs = m.cpu().snapshot();
        s.gpr = cs.gpr;
        s.sreg = cs.sreg;
        s.sp = cs.stack_pointer;
        s.pc = cs.program_counter;
        s.cycles = cs.cycles;
        s.instructions = cs.instructions_executed;
        s.jit_execs = m.cpu().jit_debug_stats().execute_count;
        s.rampz = m.bus().read_data(dev.rampz_address);
        s.sram.resize(0x20U);
        for (size_t i = 0; i < 0x20U; ++i) {
            s.sram[i] = m.bus().read_data(static_cast<u16>(kSramBase + i));
        }
        return s;
    };

    const auto interp = run(false);
    const auto jit = run(true);
    CHECK(interp.sram[0] >= 3U);
    CHECK(interp.sram[1] >= 1U);
    CHECK(interp.sram[3] == 0x5AU);
    CHECK(interp.sram[4] == 0xBEU);
    check_full_parity(interp, jit, "W5 XMEGA PMIC + TC0 + RAMPZ/ELPM", false);
}

// ============================================================================
// Workload 6: Differential Fuzz / Branch+Skip+Indirect-Jump Stress
// ============================================================================
TEST_CASE("Wave P W6: Differential fuzz branch + skip + indirect jump stress") {
    const auto& dev = devices::atmega328p;
    constexpr u16 kSramBase = 0x0100U;

    auto build_stress_prog = [](u32 seed) {
        auto next_u32 = [&seed]() -> u32 {
            seed ^= seed << 13U;
            seed ^= seed >> 17U;
            seed ^= seed << 5U;
            return seed;
        };

        std::vector<u16> code;
        // Stack + base pointers Y=0x0100, Z=0x0140
        emit_out_imm(code, 0x3DU, 0xFFU);
        emit_out_imm(code, 0x3EU, 0x08U);
        code.push_back(enc_ldi(28U, static_cast<u8>(kSramBase & 0xFFU)));
        code.push_back(enc_ldi(29U, static_cast<u8>((kSramBase >> 8U) & 0xFFU)));
        code.push_back(enc_ldi(30U, static_cast<u8>((kSramBase + 0x40U) & 0xFFU)));
        code.push_back(enc_ldi(31U, static_cast<u8>(((kSramBase + 0x40U) >> 8U) & 0xFFU)));

        // Seed registers r16..r23
        for (u8 r = 16U; r <= 23U; ++r) {
            code.push_back(enc_ldi(r, static_cast<u8>(next_u32() & 0xFFU)));
        }

        // Jump over leaf functions at the top
        const size_t jmp_main = code.size();
        code.push_back(enc_nop());

        const size_t leaf_pos = code.size();
        code.push_back(enc_add(16U, 17U));
        code.push_back(enc_mul(18U, 19U));
        code.push_back(enc_eor(20U, 0U));
        code.push_back(enc_ret());

        const size_t rcall_leaf_pos = code.size();
        code.push_back(enc_muls(20U, 21U));
        code.push_back(enc_fmul(22U, 23U));
        code.push_back(enc_add(17U, 1U));
        code.push_back(enc_ret());

        const size_t main_pos = code.size();
        patch_rjmp(code, jmp_main, main_pos);

        // Deterministic mix of skips (over 1-word and 2-word ops), STD/LDD Y/Z, MUL/MULS/FMUL, WDR/NOP, ICALL/RCALL
        for (int i = 0; i < 40; ++i) {
            const u32 op = next_u32() % 10U;
            const u8 ra = static_cast<u8>(16U + (next_u32() % 8U));
            const u8 rb = static_cast<u8>(16U + (next_u32() % 8U));
            const u8 bit = static_cast<u8>(next_u32() % 8U);
            const u8 q = static_cast<u8>(next_u32() % 32U);
            switch (op) {
                case 0:
                    code.push_back(enc_sbrc(ra, bit));
                    code.push_back(enc_inc(rb));
                    break;
                case 1:
                    code.push_back(enc_sbrs(ra, bit));
                    emit_sts(code, static_cast<u16>(kSramBase + q), rb); // 2-word skip target
                    break;
                case 2:
                    code.push_back(enc_sbic(0x1CU, bit)); // GPIOR0/PINB-like low I/O
                    code.push_back(enc_eor(ra, rb));
                    break;
                case 3:
                    code.push_back(enc_sbis(0x1CU, bit));
                    emit_lds(code, ra, static_cast<u16>(kSramBase + q)); // 2-word skip target
                    break;
                case 4:
                    code.push_back(enc_cpse(ra, rb));
                    code.push_back(enc_add(ra, rb));
                    break;
                case 5:
                    code.push_back(enc_std_y(ra, q));
                    code.push_back(enc_ldd_y(rb, q));
                    break;
                case 6:
                    code.push_back(enc_std_z(ra, q));
                    code.push_back(enc_ldd_z(rb, q));
                    break;
                case 7:
                    code.push_back(enc_mul(ra, rb));
                    code.push_back(enc_muls(ra, rb));
                    code.push_back(enc_fmul(static_cast<u8>(16U + (ra & 7U)), static_cast<u8>(16U + (rb & 7U))));
                    break;
                case 8:
                    code.push_back(enc_wdr());
                    code.push_back(enc_nop());
                    break;
                default: {
                    // Safe ICALL to leaf_pos (save/restore Z around call)
                    code.push_back(enc_push(30U));
                    code.push_back(enc_push(31U));
                    code.push_back(enc_ldi(30U, static_cast<u8>(leaf_pos & 0xFFU)));
                    code.push_back(enc_ldi(31U, static_cast<u8>((leaf_pos >> 8U) & 0xFFU)));
                    code.push_back(enc_icall());
                    code.push_back(enc_pop(31U));
                    code.push_back(enc_pop(30U));
                    const size_t rc = code.size();
                    code.push_back(enc_rcall(static_cast<int16_t>(static_cast<int64_t>(rcall_leaf_pos) - static_cast<int64_t>(rc) - 1)));
                    break;
                }
            }
        }

        // Safe IJMP to halt
        const size_t set_halt_z = code.size();
        code.push_back(enc_nop());
        code.push_back(enc_nop());
        code.push_back(enc_ijmp());
        const size_t halt_pos = code.size();
        code.push_back(enc_rjmp(-1));
        code[set_halt_z] = enc_ldi(30U, static_cast<u8>(halt_pos & 0xFFU));
        code[set_halt_z + 1U] = enc_ldi(31U, static_cast<u8>((halt_pos >> 8U) & 0xFFU));
        return code;
    };

    for (u32 seed : {0x13579BDFU, 0x2468ACE0U, 0xCAFEBABEU}) {
        const auto code = build_stress_prog(seed);
        auto run = [&](bool jit_enabled) {
            Machine m(dev);
            m.cpu().enable_jit(jit_enabled);
            m.bus().load_image(HexImage{.flash_words = code, .entry_word = 0U});
            m.run(600U);

            ParitySnapshot s;
            const auto cs = m.cpu().snapshot();
            s.gpr = cs.gpr;
            s.sreg = cs.sreg;
            s.sp = cs.stack_pointer;
            s.pc = cs.program_counter;
            s.cycles = cs.cycles;
            s.instructions = cs.instructions_executed;
            s.jit_execs = m.cpu().jit_debug_stats().execute_count;
            s.sram.resize(0x80U);
            for (size_t i = 0; i < 0x80U; ++i) {
                s.sram[i] = m.bus().read_data(static_cast<u16>(kSramBase + i));
            }
            return s;
        };

        const auto interp = run(false);
        const auto jit = run(true);
        check_full_parity(interp, jit, "W6 fuzz seed=" + std::to_string(seed));
    }
}

#endif // VIOAVR_HAVE_JIT
