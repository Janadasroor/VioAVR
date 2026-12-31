#include "vioavr/core/machine.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/gpio_port.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>
#include <vector>

namespace {

using namespace vioavr::core;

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

    u8 next_edge_byte() noexcept {
        const uint64_t r = next();
        switch (r & 0x7U) {
            case 0: return 0x00U;
            case 1: return 0xFFU;
            case 2: return static_cast<u8>(1U << ((r >> 3) & 7U));
            case 3: return static_cast<u8>(~(1U << ((r >> 3) & 7U)));
            default: return static_cast<u8>(r >> 8);
        }
    }
};

bool fuzz_device(std::string_view device_name, uint64_t seed, uint32_t iterations) {
    auto machine = Machine::create_for_device(device_name);
    if (!machine) {
        std::cerr << "[FAIL] Could not create device: " << device_name << "\n";
        return false;
    }

    auto& bus = machine->bus();
    auto& cpu = machine->cpu();
    auto& bank = machine->analog_signal_bank();
    const auto& dev = bus.device();

    // Load a small deterministic program: SEI; NOP; WDR; RJMP .-3
    // (0x9478 = SEI, 0x0000 = NOP, 0x95A8 = WDR, 0xCFFD = RJMP -3)
    const std::vector<u16> program = {0x9478U, 0x0000U, 0x95A8U, 0xCFFD, 0x0000U, 0x9588U, 0xCFFBU};
    bus.load_flash(program);
    machine->reset();

    // Collect valid I/O and extended I/O register address ranges to target.
    const u16 io_begin = dev.io_range.begin;
    u16 io_end = dev.io_range.end;
    if (dev.io_range.begin == 0x0000U) {
        // AVR8X / XMEGA: cover peripheral I/O space up to 0x0FFF
        if (io_end < 0x0FFFU) {
            io_end = 0x0FFFU;
        }
    } else if (dev.sram_range().begin > io_end + 1U) {
        // Classic AVR with extended I/O between io_range.end and SRAM start
        io_end = static_cast<u16>(dev.sram_range().begin - 1U);
    }
    const uint32_t io_span = static_cast<uint32_t>(io_end - io_begin) + 1U;

    const auto ports = machine->peripherals_of_type<GpioPort>();
    static constexpr u64 kTickDeltas[] = {1U, 2U, 7U, 16U, 64U, 257U, 1024U};
    static constexpr double kVoltages[] = {
        -1.0, 0.0, 0.5, 1.1, 2.5, 3.3, 5.0, 6.0,
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity()
    };

    SplitMix64 rng(seed);
    u64 last_cycles = cpu.cycles();

    for (uint32_t i = 0; i < iterations; ++i) {
        const uint32_t op = rng.next_u32(100U);

        if (op < 45U) {
            // Random write to I/O or extended I/O register
            const u16 addr = static_cast<u16>(io_begin + rng.next_u32(io_span));
            const u8 val = rng.next_edge_byte();
            bus.write_data(addr, val);
        } else if (op < 65U) {
            // Random read from I/O or extended I/O register
            const u16 addr = static_cast<u16>(io_begin + rng.next_u32(io_span));
            volatile u8 read_val = bus.read_data(addr);
            (void)read_val;
        } else if (op < 78U) {
            // Tick all peripherals directly with varied deltas
            const u64 delta = kTickDeltas[rng.next_u32(7U)];
            bus.tick_peripherals(delta);
        } else if (op < 86U) {
            // Advance CPU execution (interleaved with dirty peripheral state)
            cpu.run(1U + rng.next_u32(32U));
            const u64 now_cycles = cpu.cycles();
            if (now_cycles < last_cycles) {
                std::cerr << "[FAIL] " << device_name << ": non-monotonic cycles ("
                          << now_cycles << " < " << last_cycles << ") at iter " << i << "\n";
                return false;
            }
            last_cycles = now_cycles;
        } else if (op < 92U) {
            // Toggle external digital pin on a GPIO port
            if (!ports.empty()) {
                GpioPort* port = ports[rng.next_u32(static_cast<uint32_t>(ports.size()))];
                const u8 bit = static_cast<u8>(rng.next_u32(8U));
                const PinLevel level = (rng.next_u32(2U) == 0U) ? PinLevel::low : PinLevel::high;
                (void)port->on_external_pin_change(port->pin_address(), bit, level);
                port->set_input_levels(rng.next_edge_byte());
            }
        } else if (op < 97U) {
            // Inject analog voltage (including edge values: negative, NaN, Inf)
            const u8 ch = static_cast<u8>(rng.next_u32(32U));
            const double v = (rng.next_u32(2U) == 0U)
                ? kVoltages[rng.next_u32(10U)]
                : (static_cast<double>(rng.next_u32(5000U)) * 0.001);
            bank.set_voltage(ch, v);
            const double stored = bank.voltage(ch);
            if (!std::isfinite(stored) || stored < 0.0) {
                std::cerr << "[FAIL] " << device_name << ": non-finite or negative bank voltage "
                          << stored << " on ch " << static_cast<int>(ch) << "\n";
                return false;
            }
        } else if (op < 99U) {
            // OOB memory probe safety
            (void)bus.read_data(0xFFFFU);
            bus.write_data(0xFFFFU, rng.next_edge_byte());
        } else {
            // Mid-operation hardware reset from dirty peripheral state
            machine->reset();
            last_cycles = cpu.cycles();
        }
    }

    // Final invariant: clean reset after fuzzing and check analog signal bank finiteness
    machine->reset();
    for (u8 ch = 0; ch < 32U; ++ch) {
        if (!std::isfinite(bank.voltage(ch))) {
            std::cerr << "[FAIL] " << device_name << ": non-finite analog voltage after reset\n";
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    uint32_t iters_per_device = 1500U;
    if (const char* env = std::getenv("VIOAVR_FUZZ_ITERS")) {
        const long parsed = std::strtol(env, nullptr, 10);
        if (parsed > 0 && parsed <= 1000000L) {
            iters_per_device = static_cast<uint32_t>(parsed);
        }
    }

    // Representative MCUs spanning every major AVR architecture & peripheral family
    static constexpr std::string_view kTargetDevices[] = {
        "ATmega328P",   // Classic mega baseline (Timer0/1/2, ADC, AC, UART, SPI, TWI, WDT, EEPROM)
        "ATmega2560",   // Large mega (6 timers, 4 UARTs, XMEM, 16-ch ADC, EIND/RAMPZ)
        "ATmega32U4",   // USB AVR (USB, PLL, 10-bit Timer4)
        "AT90PWM316",   // Power-stage AVR (PSC0/1/2, DAC, 3x AC, ADC)
        "AT90CAN128",   // CAN AVR (15-MOB CAN controller)
        "ATmega3290P",  // LCD AVR (LCD controller)
        "ATtiny85",     // Classic tiny (USI, PLL, Timer1)
        "ATtiny861",    // Classic tiny (Timer10, USI)
        "ATtiny1634",   // Classic tiny (dual UART, USI)
        "ATxmega128A1", // XMEGA (DMA, EVSYS, AWEX, IRCOM, EBI, DAC, TC, RTC, CLKCTRL)
        "ATmega4809",   // megaAVR-0 (TCA, TCB, CCL, EVSYS, NVMCTRL, RTC, USART, SPI, TWI)
        "ATtiny412",    // tinyAVR-1 (TCA, TCB, TCD, CCL, DAC, VREF, BOD, WDT)
        "AVR128DA48",   // AVR-DA (TCA, TCB, TCD, ZCD, PTC, EVSYS, DAC, AC, ADC, NVMCTRL)
        "AVR64EA48",    // AVR-EA (ADCEA, TCE, CFD, OPAMP, MVIO, ZCD)
        "AVR64DU32",    // AVR-DU (USB8x, modern AVR8X)
    };

    uint64_t seed = 0x56494F4156523133ULL; // "VIOAVR13"
    size_t passed = 0;
    size_t total = 0;

    for (std::string_view dev : kTargetDevices) {
        ++total;
        seed += 0x9E3779B97F4A7C15ULL;
        if (!fuzz_device(dev, seed, iters_per_device)) {
            return 1;
        }
        ++passed;
    }

    std::cout << "PASS: Peripheral register fuzzer passed " << passed << "/" << total
              << " AVR families (" << iters_per_device << " ops/device, "
              << (passed * iters_per_device) << " total ops)\n";
    return 0;
}
