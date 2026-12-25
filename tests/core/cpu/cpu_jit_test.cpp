#include "doctest.h"
#include <memory>
#include "vioavr/core/device.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/devices/atmega2560.hpp"

#ifdef VIOAVR_HAVE_JIT
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/viospice.hpp"

namespace {

using namespace vioavr::core;
using namespace vioavr::core::devices;

constexpr u16 encode_ldi(u8 dst, u8 imm) {
    return static_cast<u16>(0xE000U | ((imm & 0xF0U) << 4U) | ((dst - 16U) << 4U) | (imm & 0x0FU));
}
constexpr u16 encode_mov(u8 dst, u8 src) {
    return static_cast<u16>(0x2C00U | (dst << 4U) | (src & 0x0FU) | ((src & 0x10U) << 5U));
}
constexpr u16 encode_add(u8 dst, u8 src) {
    return static_cast<u16>(0x0C00U | (dst << 4U) | (src & 0x0FU) | ((src & 0x10U) << 5U));
}
constexpr u16 encode_sub(u8 dst, u8 src) {
    return static_cast<u16>(0x1800U | (dst << 4U) | (src & 0x0FU) | ((src & 0x10U) << 5U));
}
constexpr u16 encode_and(u8 dst, u8 src) {
    return static_cast<u16>(0x2000U | (dst << 4U) | (src & 0x0FU) | ((src & 0x10U) << 5U));
}
constexpr u16 encode_or(u8 dst, u8 src) {
    return static_cast<u16>(0x2800U | (dst << 4U) | (src & 0x0FU) | ((src & 0x10U) << 5U));
}
constexpr u16 encode_eor(u8 dst, u8 src) {
    return static_cast<u16>(0x2400U | (dst << 4U) | (src & 0x0FU) | ((src & 0x10U) << 5U));
}
constexpr u16 encode_subi(u8 dst, u8 imm) {
    return static_cast<u16>(0x5000U | ((imm & 0xF0U) << 4U) | ((dst - 16U) << 4U) | (imm & 0x0FU));
}
constexpr u16 encode_cpi(u8 dst, u8 imm) {
    return static_cast<u16>(0x3000U | ((imm & 0xF0U) << 4U) | ((dst - 16U) << 4U) | (imm & 0x0FU));
}
constexpr u16 encode_andi(u8 dst, u8 imm) {
    return static_cast<u16>(0x7000U | ((imm & 0xF0U) << 4U) | ((dst - 16U) << 4U) | (imm & 0x0FU));
}
constexpr u16 encode_ori(u8 dst, u8 imm) {
    return static_cast<u16>(0x6000U | ((imm & 0xF0U) << 4U) | ((dst - 16U) << 4U) | (imm & 0x0FU));
}
constexpr u16 encode_lds(u8 dst) {
    return static_cast<u16>(0x9000U | (dst << 4U));
}
constexpr u16 encode_sts(u8 src) {
    return static_cast<u16>(0x9200U | (src << 4U));
}
constexpr u16 encode_push(u8 src) {
    return static_cast<u16>(0x920FU | (src << 4U));
}
constexpr u16 encode_pop(u8 dst) {
    return static_cast<u16>(0x900FU | (dst << 4U));
}
constexpr u16 encode_in(u8 dst, u8 io_offs) {
    return static_cast<u16>(0xB000U | (dst << 4U) | ((io_offs & 0x30U) << 5U) | (io_offs & 0x0FU));
}
constexpr u16 encode_out(u8 src, u8 io_offs) {
    return static_cast<u16>(0xB800U | (src << 4U) | ((io_offs & 0x30U) << 5U) | (io_offs & 0x0FU));
}
constexpr u16 encode_lsr(u8 dst) {
    return static_cast<u16>(0x9406U | (dst << 4U));
}
constexpr u16 encode_asr(u8 dst) {
    return static_cast<u16>(0x9405U | (dst << 4U));
}
constexpr u16 encode_ror(u8 dst) {
    return static_cast<u16>(0x9407U | (dst << 4U));
}
constexpr u16 encode_rjmp(int16_t disp) {
    return static_cast<u16>(0xC000U | (disp & 0x0FFFU));
}
constexpr u16 encode_rcall(int16_t disp) {
    return static_cast<u16>(0xD000U | (disp & 0x0FFFU));
}
constexpr u16 encode_brbs(int8_t disp, u8 bit) {
    return static_cast<u16>(0xF400U | (bit << 3U) | (disp & 0x3FU));
}
constexpr u16 encode_brbc(int8_t disp, u8 bit) {
    return static_cast<u16>(0xF000U | (bit << 3U) | (disp & 0x3FU));
}
constexpr u16 encode_sbrc(u8 reg, u8 bit) {
    return static_cast<u16>(0xFC00U | (reg << 4U) | bit);
}
constexpr u16 encode_sbrs(u8 reg, u8 bit) {
    return static_cast<u16>(0xFE00U | (reg << 4U) | bit);
}
constexpr u16 encode_movw(u8 dst, u8 src) {
    return static_cast<u16>(0x0100U | ((dst / 2) << 4U) | (src / 2));
}
constexpr u16 encode_adc(u8 dst, u8 src) {
    return static_cast<u16>(0x1C00U | (dst << 4U) | (src & 0x0FU) | ((src & 0x10U) << 5U));
}
constexpr u16 encode_sbc(u8 dst, u8 src) {
    return static_cast<u16>(0x0800U | (dst << 4U) | (src & 0x0FU) | ((src & 0x10U) << 5U));
}
constexpr u16 encode_cpc(u8 dst, u8 src) {
    return static_cast<u16>(0x0400U | (dst << 4U) | (src & 0x0FU) | ((src & 0x10U) << 5U));
}
constexpr u16 encode_com(u8 dst) {
    return static_cast<u16>(0x9400U | (dst << 4U));
}
constexpr u16 encode_neg(u8 dst) {
    return static_cast<u16>(0x9401U | (dst << 4U));
}
constexpr u16 encode_inc(u8 dst) {
    return static_cast<u16>(0x9403U | (dst << 4U));
}
constexpr u16 encode_dec(u8 dst) {
    return static_cast<u16>(0x940AU | (dst << 4U));
}
constexpr u16 encode_swap(u8 dst) {
    return static_cast<u16>(0x9402U | (dst << 4U));
}
constexpr u16 encode_bset(u8 bit) {
    return static_cast<u16>(0x9408U | (bit << 4U));
}
constexpr u16 encode_bclr(u8 bit) {
    return static_cast<u16>(0x9488U | (bit << 4U));
}

// Run the same firmware with and without JIT, compare snapshots
static void run_with_and_without_jit(const HexImage& image, u32 steps) {
    // Run without JIT (interpreter only)
    CpuSnapshot ref {};
    {
        auto bus_ref = std::make_unique<MemoryBus>(atmega328p);
        auto cpu_ref = std::make_unique<AvrCpu>(*bus_ref);
        bus_ref->load_image(image);
        cpu_ref->run(steps);
        ref = cpu_ref->snapshot();
    }

    // Run with JIT
    CpuSnapshot jit {};
    {
        auto bus_jit = std::make_unique<MemoryBus>(atmega328p);
        auto cpu_jit = std::make_unique<AvrCpu>(*bus_jit);
        cpu_jit->enable_jit(true);
        bus_jit->load_image(image);
        cpu_jit->run(steps);
        jit = cpu_jit->snapshot();
    }

    CHECK_MESSAGE(ref.gpr == jit.gpr, "GPR mismatch at " << image.entry_word);
    CHECK(ref.sreg == jit.sreg);
    CHECK(ref.program_counter == jit.program_counter);
    CHECK(ref.stack_pointer == jit.stack_pointer);
    CHECK(ref.cycles == jit.cycles);
    CHECK(ref.instructions_executed == jit.instructions_executed);
}

TEST_CASE("JIT Basic Instructions") {
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0xABU),
            encode_ldi(17U, 0xCDU),
            encode_mov(18U, 16U),
            encode_add(16U, 17U),
            encode_sub(17U, 18U),
            encode_and(19U, 16U),
            0x0000U, 0x0000U, 0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 20);
}

TEST_CASE("JIT Arithmetic and Flags") {
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0x01U),
            encode_ldi(17U, 0x80U),
            encode_add(16U, 17U),
            encode_sub(17U, 16U),
            encode_andi(16U, 0xF0U),
            encode_ori(17U, 0x0FU),
            encode_cpi(16U, 0x80U),
            0x0000U, 0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 20);
}

TEST_CASE("JIT Branch Instructions") {
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0x05U),
            encode_ldi(17U, 0x03U),
            encode_sub(16U, 17U),
            encode_brbc(2, 2),
            encode_ldi(18U, 0xFFU),
            encode_ldi(18U, 0xAAU),
            encode_rjmp(2),
            encode_ldi(19U, 0xFFU),
            encode_ldi(19U, 0xBBU),
            encode_rjmp(-2),
            0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 30);
}

TEST_CASE("JIT Register Operations") {
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0xAAU),
            encode_ldi(17U, 0x55U),
            encode_ldi(18U, 0xFFU),
            encode_movw(20U, 16U),
            encode_eor(16U, 17U),
            encode_or(17U, 18U),
            encode_and(18U, 20U),
            0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 30);
}

TEST_CASE("JIT Stack Operations") {
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0x12U),
            encode_ldi(17U, 0x34U),
            encode_push(16U),
            encode_push(17U),
            encode_pop(18U),
            encode_pop(19U),
            0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 20);
}

TEST_CASE("JIT Shift Operations") {
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0x8AU),
            encode_lsr(16U),
            encode_ldi(17U, 0x83U),
            encode_asr(17U),
            encode_ldi(18U, 0x01U),
            encode_ror(18U),
            0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 20);
}

TEST_CASE("JIT Subroutine Call and Return") {
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0x42U),
            encode_rcall(3),
            encode_ldi(17U, 0x99U),
            0x0000U,
            encode_ldi(18U, 0x77U),
            static_cast<u16>(0x9508U),
            0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 20);
}

TEST_CASE("JIT Skip Instructions") {
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0x00U),
            encode_ldi(17U, 0xFFU),
            encode_sbrc(16U, 0),
            encode_ldi(18U, 0x01U),
            encode_sbrs(17U, 7),
            encode_ldi(19U, 0x02U),
            encode_sbrc(17U, 0),
            encode_ldi(20U, 0x03U),
            encode_sbrs(16U, 0),
            encode_ldi(21U, 0x04U),
            0x0000U, 0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 30);
}

TEST_CASE("JIT LDS STS") {
    uint16_t data_addr = 0x0100;
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0x42U),
            encode_sts(16U),
            static_cast<u16>(data_addr),
            encode_lds(17U),
            static_cast<u16>(data_addr),
            0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 20);
}

TEST_CASE("JIT IN OUT") {
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0xAAU),
            encode_out(16U, 0x05U),
            encode_in(17U, 0x05U),
            0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 15);
}

TEST_CASE("JIT ADC SBC CPC COM NEG INC DEC SWAP") {
    auto image = HexImage{
        .flash_words = {
            encode_ldi(16U, 0x01U),
            encode_ldi(17U, 0x01U),
            encode_adc(16U, 17U),

            encode_bset(0),
            encode_adc(16U, 17U),
            encode_bclr(0),

            encode_sbc(16U, 17U),

            encode_cpc(17U, 17U),

            encode_ldi(18U, 0xABU),
            encode_com(18U),

            encode_ldi(19U, 0x01U),
            encode_neg(19U),

            encode_ldi(20U, 0x05U),
            encode_inc(20U),

            encode_ldi(21U, 0x05U),
            encode_dec(21U),

            encode_ldi(22U, 0xABU),
            encode_swap(22U),

            encode_ldi(23U, 0x80U),
            encode_neg(23U),
            0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(image, 30);
}


static u16 encode_ldd_y(u8 rd, u8 q) {
    return static_cast<u16>(0x8008U | ((q & 0x20U) << 8U) | ((q & 0x18U) << 7U) | ((rd & 0x1FU) << 4U) | (q & 0x07U));
}
static u16 encode_std_y(u8 rr, u8 q) {
    return static_cast<u16>(0x8208U | ((q & 0x20U) << 8U) | ((q & 0x18U) << 7U) | ((rr & 0x1FU) << 4U) | (q & 0x07U));
}
static u16 encode_mul(u8 rd, u8 rr) {
    return static_cast<u16>(0x9C00U | ((rr & 0x10U) << 5U) | ((rd & 0x1FU) << 4U) | (rr & 0x0FU));
}
static u16 encode_adiw(u8 pair, u8 k) {
    return static_cast<u16>(0x9600U | ((k & 0x30U) << 2U) | ((pair & 0x03U) << 4U) | (k & 0x0FU));
}
static u16 encode_sbiw(u8 pair, u8 k) {
    return static_cast<u16>(0x9700U | ((k & 0x30U) << 2U) | ((pair & 0x03U) << 4U) | (k & 0x0FU));
}

TEST_CASE("JIT Parity: LDD/STD Y+q displacements (q = 8, 16, 24, 32, 40, 56, 63)") {
    std::vector<u16> words = {
        encode_ldi(28U, 0x00U), // Y = 0x0200 (SRAM)
        encode_ldi(29U, 0x02U),
    };
    const u8 qs[] = {8, 16, 24, 32, 40, 56, 63};
    u8 val = 0x11U;
    for (u8 q : qs) {
        words.push_back(encode_ldi(16U, val));
        words.push_back(encode_std_y(16U, q));
        val = static_cast<u8>(val + 0x11U);
    }
    u8 rd = 17U;
    for (u8 q : qs) {
        words.push_back(encode_ldd_y(rd++, q));
    }
    words.push_back(0x0000U); // NOP
    words.push_back(0xCFFEU); // RJMP -2
    HexImage image{.flash_words = words, .entry_word = 0U};
    run_with_and_without_jit(image, 40);
}

TEST_CASE("JIT Parity: SREG preservation (AND/OR/EOR/MUL/LSR/ASR/ROR) and ADIW/SBIW V") {
    std::vector<u16> words = {
        // Set all SREG flags via LDI + OUT SREG (IO 0x3F)
        encode_ldi(16U, 0xFFU),
        encode_out(16U, 0x3FU),
        encode_ldi(16U, 0xAAU),
        encode_ldi(17U, 0x55U),
        encode_and(16U, 17U), // preserves I, T, H, C
        encode_or(16U, 17U),  // preserves I, T, H, C
        encode_eor(16U, 17U), // preserves I, T, H, C
        encode_mul(16U, 17U), // preserves bits 7:2 (I, T, H, S, V, N)
        encode_lsr(16U),      // preserves H
        encode_asr(16U),      // preserves H
        encode_ror(16U),      // preserves H
        // ADIW 0xFFFF + 1 -> 0x0000 (C=1, Z=1, N=0, V=0, S=0, H preserved)
        encode_ldi(24U, 0xFFU),
        encode_ldi(25U, 0xFFU),
        encode_adiw(0U, 1U),
        // SBIW 0x0000 - 1 -> 0xFFFF (C=1, Z=0, N=1, V=0, S=1, H preserved)
        encode_ldi(26U, 0x00U),
        encode_ldi(27U, 0x00U),
        encode_sbiw(1U, 1U),
        0x0000U,
    };
    HexImage image{.flash_words = words, .entry_word = 0U};
    run_with_and_without_jit(image, 25);
}

TEST_CASE("JIT Parity: LDD GPR aliasing, skip-at-block-end, RETI=4cyc, and ELPM/SPM Z+") {
    // 1. LDD Y+5 reads GPR R5 via register_file_range in both JIT and interpreter
    HexImage gpr_img{
        .flash_words = {
            encode_ldi(20U, 0x77U),
            encode_ldi(28U, 0x00U), // Y = 0x0000
            encode_ldi(29U, 0x00U),
            encode_std_y(20U, 5U),  // R5 = 0x77
            encode_ldd_y(21U, 5U),  // R21 = R5 (must read GPR 0x77)
            0x0000U,
        },
        .entry_word = 0U
    };
    run_with_and_without_jit(gpr_img, 10);

    // 2. ELPM Z+ wraps RAMPZ when Z == 0xFFFF
    MemoryBus bus{devices::atmega2560};
    AvrCpu cpu{bus};
    cpu.reset();
    cpu.set_rampz(0x01U);
    cpu.write_register(30U, 0xFFU);
    cpu.write_register(31U, 0xFFU);
    HexImage elpm_img{.flash_words = {0x9007U, 0x9588U}, .entry_word = 0U}; // ELPM R0, Z+; SLEEP
    bus.load_image(elpm_img);
    cpu.step();
    const u16 new_z = static_cast<u16>(cpu.registers()[30U] | (static_cast<u16>(cpu.registers()[31U]) << 8U));
    CHECK(new_z == 0x0000U);
    CHECK(cpu.rampz() == 0x02U);

    // 3. SPM Z+ (0x95F8) post-increments Z by 2 in step() without halting
    MemoryBus bus2{atmega328p};
    AvrCpu cpu2{bus2};
    cpu2.reset();
    cpu2.write_register(30U, 0x10U);
    cpu2.write_register(31U, 0x00U);
    // Unlock SPMCSR (0x37 IO) with SPMEN=1 then execute SPM Z+ (0x95F8)
    HexImage spm_img{.flash_words = {encode_ldi(16U, 0x01U), encode_out(16U, 0x37U), 0x95F8U, 0x0000U}, .entry_word = 0U};
    bus2.load_image(spm_img);
    cpu2.step(); // LDI R16, 1
    cpu2.step(); // OUT SPMCSR, R16
    cpu2.step(); // SPM Z+
    CHECK(cpu2.program_counter() == 3U);
    const u16 spm_z = static_cast<u16>(cpu2.registers()[30U] | (static_cast<u16>(cpu2.registers()[31U]) << 8U));
    CHECK(spm_z == 0x0012U);

    // 4. RETI takes 4 cycles on 16-bit PC (interpreter)
    MemoryBus bus3{atmega328p};
    AvrCpu cpu3{bus3};
    cpu3.reset();
    HexImage reti_img{.flash_words = {0x9518U, 0x0000U}, .entry_word = 0U};
    bus3.load_image(reti_img);
    cpu3.set_stack_pointer(0x08FDU);
    bus3.write_data(0x08FEU, 0x00U);
    bus3.write_data(0x08FFU, 0x01U);
    const u64 before = cpu3.cycles();
    cpu3.step();
    CHECK(cpu3.cycles() - before == 4U);
}

TEST_CASE("VioSpice step_duration overshoot debt and JIT loop parity") {
    const HexImage loop_img {
        .flash_words = {
            0x9A20U, // SBI DDRB, 0
            0x9A28U, // SBI PORTB, 0
            0xEC87U, // LDI r24, 199
            0xE090U, // LDI r25, 0
            0x9701U, // SBIW r24, 1 (2 cycles)
            0xF7F1U, // BRNE .-2    (2 cycles taken, 1 not taken)
            0x9828U, // CBI PORTB, 0
            0xCFFFU, // RJMP .-2
        },
        .entry_word = 0U,
    };

    // Sub-microsecond dt=62.5ns (1 cycle/step at 16 MHz) must stay 1.0x real time
    // for both interpreter and JIT instead of running 2x-4x fast.
    for (bool use_jit : {false, true}) {
        VioSpice spice {atmega328p};
        spice.set_frequency(16000000.0);
        spice.bus().load_image(loop_img);
        spice.cpu().reset();
        spice.cpu().enable_jit(use_jit);

        constexpr double dt = 62.5e-9;
        bool saw_high = false;
        double t = 0.0, t_rise = 0.0, t_fall = 0.0;
        u64 rise_cycles = 0, fall_cycles = 0;
        for (int i = 0; i < 1200; ++i) {
            spice.step_duration(dt);
            t += dt;
            const bool high = (spice.bus().read_data(0x25U) & 0x01U) != 0U;
            if (!saw_high && high) {
                saw_high = true;
                t_rise = t;
                rise_cycles = spice.cpu().cycles();
            } else if (saw_high && !high) {
                t_fall = t;
                fall_cycles = spice.cpu().cycles();
                break;
            }
        }
        REQUIRE(saw_high);
        REQUIRE(t_fall > t_rise);
        const double width_us = (t_fall - t_rise) * 1e6;
        const u64 dcycles = fall_cycles - rise_cycles;
        CHECK(dcycles >= 794U);
        CHECK(dcycles <= 808U);
        CHECK(width_us >= 49.5);
        CHECK(width_us <= 50.8);
    }

    // Direct run() cycle parity for DEC+BRNE and SBIW+BRNE loops
    for (const auto& img : {
        HexImage{.flash_words = {0xEC88U, 0x958AU, 0xF7F1U, 0xCFFFU}, .entry_word = 0U},
        HexImage{.flash_words = {0xEC88U, 0xE090U, 0x9701U, 0xF7F1U, 0xCFFFU}, .entry_word = 0U},
    }) {
        MemoryBus bus_i {atmega328p};
        MemoryBus bus_j {atmega328p};
        bus_i.load_image(img);
        bus_j.load_image(img);
        AvrCpu cpu_i {bus_i};
        AvrCpu cpu_j {bus_j};
        cpu_i.reset();
        cpu_j.reset();
        cpu_i.enable_jit(false);
        cpu_j.enable_jit(true);
        cpu_i.run(900U);
        cpu_j.run(900U);
        CHECK(cpu_i.cycles() == cpu_j.cycles());
        CHECK(cpu_i.instructions_executed() == cpu_j.instructions_executed());
        CHECK(cpu_i.program_counter() == cpu_j.program_counter());
        CHECK(cpu_i.registers()[24] == cpu_j.registers()[24]);
        CHECK(cpu_i.registers()[25] == cpu_j.registers()[25]);
    }
}

} // namespace
#else
TEST_CASE("JIT skipped on Windows") {}
#endif
