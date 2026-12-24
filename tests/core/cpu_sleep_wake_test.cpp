#include "doctest.h"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/cpu_control.hpp"
#include "vioavr/core/device.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/timer8.hpp"
#include "vioavr/core/devices/atmega328p.hpp"

namespace {

constexpr vioavr::core::u16 encode_ldi(const vioavr::core::u8 destination, const vioavr::core::u8 immediate)
{
    return static_cast<vioavr::core::u16>(
        0xE000U |
        ((static_cast<vioavr::core::u16>(immediate & 0xF0U)) << 4U) |
        (static_cast<vioavr::core::u16>(destination - 16U) << 4U) |
        (immediate & 0x0FU)
    );
}

constexpr vioavr::core::u16 encode_out(const vioavr::core::u8 io_offset, const vioavr::core::u8 source)
{
    return static_cast<vioavr::core::u16>(
        0xB800U |
        ((static_cast<vioavr::core::u16>(source) & 0x1FU) << 4U) |
        ((static_cast<vioavr::core::u16>(io_offset) & 0x30U) << 5U) |
        (io_offset & 0x0FU)
    );
}

constexpr vioavr::core::u16 encode_sts(const vioavr::core::u8 source)
{
    return static_cast<vioavr::core::u16>(0x9200U | (static_cast<vioavr::core::u16>(source) << 4U));
}

constexpr vioavr::core::u16 kSei = 0x9478U;
constexpr vioavr::core::u16 kSleep = 0x9588U;
constexpr vioavr::core::u16 kReti = 0x9518U;
constexpr vioavr::core::u16 kNop = 0x0000U;

}  // namespace

TEST_CASE("CPU Sleep and Wake Test")
{
    using vioavr::core::AvrCpu;
    using vioavr::core::CpuControl;
    using vioavr::core::CpuState;
    using vioavr::core::HexImage;
    using vioavr::core::MemoryBus;
    using vioavr::core::Timer8;
    using vioavr::core::devices::atmega328p;

    MemoryBus bus {atmega328p};
    Timer8 timer0 {"TIMER0", atmega328p.timers8[0]};
    bus.attach_peripheral(timer0);
    AvrCpu cpu {bus};
    CpuControl cpu_ctrl {cpu, atmega328p};
    bus.attach_peripheral(cpu_ctrl);

    // ATmega328P TIMER0_COMPA_vect = vector 14 -> word address 28 (0x1C)
    std::vector<vioavr::core::u16> flash(32U, kNop);
    flash[0]  = encode_ldi(16U, 10U);                                   // OCR0A = 10
    flash[1]  = encode_out(0x27U, 16U);                                 // OUT OCR0A (0x47 - 0x20)
    flash[2]  = encode_ldi(19U, 0x02U);                                 // OCIE0A
    flash[3]  = encode_sts(19U);
    flash[4]  = atmega328p.timers8[0].timsk_address;                    // STS TIMSK0, r19
    flash[5]  = encode_ldi(21U, 0x01U);                                 // SMCR.SE = 1 (Idle mode)
    flash[6]  = encode_out(static_cast<vioavr::core::u8>(atmega328p.smcr_address - 0x20U), 21U);
    flash[7]  = encode_ldi(20U, 0x01U);                                 // CS00 = 1
    flash[8]  = encode_out(0x25U, 20U);                                 // OUT TCCR0B (0x45 - 0x20)
    flash[9]  = kSei;
    flash[10] = kSleep;
    flash[11] = encode_ldi(18U, 0x55U);                                 // executes after wake/RETI
    flash[28] = encode_ldi(17U, 0x77U);                                 // TIMER0_COMPA ISR body
    flash[29] = kReti;

    bus.load_image(HexImage {
        .flash_words = flash,
        .entry_word = 0U
    });

    cpu.reset();

    // Steps 0..9 run setup through SEI; step 10 executes SLEEP (PC 10 -> 11).
    auto run_to_sleep = [&]() {
        for (int i = 0; i < 10; ++i) cpu.step();
    };

    SUBCASE("Reach sleep state") {
        run_to_sleep();
        const auto snapshot = cpu.snapshot();
        CHECK(snapshot.program_counter == 11U);
        CHECK(snapshot.state == CpuState::sleeping);
    }

    SUBCASE("Wake from sleep via Timer interrupt") {
        run_to_sleep();
        CHECK(cpu.state() == CpuState::sleeping);

        int watchdog = 1000;
        while (cpu.state() == CpuState::sleeping && --watchdog > 0) {
            cpu.step();
        }
        CHECK(watchdog > 0);
        CHECK(cpu.snapshot().state == CpuState::running);
        CHECK(cpu.snapshot().in_interrupt_handler);
    }

    SUBCASE("ISR Execution and RETI") {
        run_to_sleep();

        int watchdog = 1000;
        while (cpu.state() == CpuState::sleeping && --watchdog > 0) {
            cpu.step();
        }
        while (cpu.snapshot().in_interrupt_handler && --watchdog > 0) {
            cpu.step();
        }
        CHECK(watchdog > 0);

        const auto snapshot = cpu.snapshot();
        CHECK(snapshot.program_counter == 11U);
        CHECK_FALSE(snapshot.in_interrupt_handler);
        CHECK(snapshot.gpr[17] == 0x77U);

        cpu.step(); // Execute LDI R18, 0x55 at PC 11
        CHECK(cpu.snapshot().gpr[18] == 0x55U);
    }
}
