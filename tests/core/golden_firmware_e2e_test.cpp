#include "doctest.h"

#include "vioavr/core/adc.hpp"
#include "vioavr/core/analog_comparator.hpp"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/spi.hpp"
#include "vioavr/core/twi.hpp"
#include "vioavr/core/uart.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace vioavr::core;

namespace {

// ---------------------------------------------------------------------------
// Toolchain discovery & temp directory RAII helper
// ---------------------------------------------------------------------------

std::string find_tool(const char* name, const char* fallback) {
    if (fallback && fs::exists(fallback)) {
        return fallback;
    }
    const char* path_env = std::getenv("PATH");
    if (!path_env) return {};
    std::istringstream iss(path_env);
    std::string dir;
    while (std::getline(iss, dir, ':')) {
        fs::path candidate = fs::path(dir) / name;
        if (fs::exists(candidate)) {
            return candidate.string();
        }
    }
    return {};
}

struct AvrToolchain {
    std::string gcc;
    std::string objcopy;
    [[nodiscard]] bool available() const noexcept {
        return !gcc.empty() && !objcopy.empty();
    }
};

const AvrToolchain& get_toolchain() {
    static const AvrToolchain tc{
        find_tool("avr-gcc", "/usr/bin/avr-gcc"),
        find_tool("avr-objcopy", "/usr/bin/avr-objcopy"),
    };
    return tc;
}

class TempDir {
public:
    explicit TempDir(const std::string& tag) {
        long pid = 0;
#if defined(__unix__) || defined(__APPLE__)
        pid = static_cast<long>(::getpid());
#endif
        path_ = fs::temp_directory_path() / ("vioavr_golden_" + tag + "_" + std::to_string(pid));
        fs::remove_all(path_);
        fs::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    [[nodiscard]] const fs::path& path() const noexcept { return path_; }

private:
    fs::path path_;
};

std::string compile_avr_firmware(const TempDir& tmp,
                                 const std::string& name,
                                 const std::string& c_source,
                                 const std::string& extra_flags = "") {
    const auto& tc = get_toolchain();
    if (!tc.available()) {
        return {};
    }

    const fs::path src_path = tmp.path() / (name + ".c");
    const fs::path elf_path = tmp.path() / (name + ".elf");
    const fs::path hex_path = tmp.path() / (name + ".hex");
    const fs::path err_path = tmp.path() / (name + ".err");

    {
        std::ofstream ofs(src_path, std::ios::binary | std::ios::trunc);
        REQUIRE(ofs.good());
        ofs << c_source;
    }

    std::string cc_cmd = "\"" + tc.gcc + "\" -mmcu=atmega328p -Os -DF_CPU=16000000UL "
                         "-std=c99 -Wall -Wextra " + extra_flags + " "
                         "-o \"" + elf_path.string() + "\" \"" + src_path.string() + "\" "
                         "2> \"" + err_path.string() + "\"";
    int cc_rc = std::system(cc_cmd.c_str());
    if (cc_rc != 0) {
        std::ifstream efs(err_path);
        std::string err_text((std::istreambuf_iterator<char>(efs)),
                             std::istreambuf_iterator<char>());
        FAIL("avr-gcc failed for " << name << ":\n" << err_text);
    }

    std::string oc_cmd = "\"" + tc.objcopy + "\" -j .text -j .data -O ihex "
                         "\"" + elf_path.string() + "\" \"" + hex_path.string() + "\" "
                         "2>> \"" + err_path.string() + "\"";
    int oc_rc = std::system(oc_cmd.c_str());
    if (oc_rc != 0) {
        FAIL("avr-objcopy failed for " << name);
    }
    REQUIRE(fs::exists(hex_path));
    return hex_path.string();
}

std::unique_ptr<Machine> load_atmega328p(const std::string& hex_path, bool enable_jit) {
    auto machine = Machine::create_for_device("atmega328p");
    REQUIRE(machine != nullptr);
    auto image = HexImageLoader::load_file(hex_path, machine->bus().device());
    machine->bus().load_image(image);
    machine->reset();
    machine->cpu().enable_jit(enable_jit);
    return machine;
}

std::vector<bool> execution_modes() {
#ifdef VIOAVR_HAVE_JIT
    return {false, true};
#else
    return {false};
#endif
}

u8 read_u8(Machine& m, u16 addr) {
    return m.bus().read_data(addr);
}

u16 read_u16_le(Machine& m, u16 addr) {
    const u16 lo = m.bus().read_data(addr);
    const u16 hi = m.bus().read_data(static_cast<u16>(addr + 1U));
    return static_cast<u16>(lo | (hi << 8U));
}

u32 read_u32_le(Machine& m, u16 addr) {
    const u32 b0 = m.bus().read_data(addr);
    const u32 b1 = m.bus().read_data(static_cast<u16>(addr + 1U));
    const u32 b2 = m.bus().read_data(static_cast<u16>(addr + 2U));
    const u32 b3 = m.bus().read_data(static_cast<u16>(addr + 3U));
    return b0 | (b1 << 8U) | (b2 << 16U) | (b3 << 24U);
}

// Fixed SRAM mailbox base on ATmega328P (SRAM = 0x0100..0x08FF).
// Far above .data/.bss and far below stack top (0x08FF).
constexpr u16 kMailboxAddr = 0x0600U;

// ATmega328P data-space addresses used for external stimuli / pin reads
constexpr u16 kPIND  = 0x29U;
constexpr u16 kPORTD = 0x2BU;
constexpr u16 kPINB  = 0x23U;
constexpr u16 kPORTB = 0x25U;
constexpr u16 kSPSR  = 0x4DU;
constexpr u16 kACSR  = 0x50U;
constexpr u16 kEECR  = 0x3FU;

// Minimal mock TWI slave peripheral for end-to-end master TX verification
class MockTwiSlave final : public IoPeripheral {
public:
    explicit MockTwiSlave(u8 addr7) : addr7_(addr7) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "MockTwiSlave"; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override { return {}; }
    void reset() noexcept override {
        selected_ = false;
        stop_count_ = 0;
        received_.clear();
    }
    void tick(u64) noexcept override {}
    [[nodiscard]] u8 read(u16) noexcept override { return 0; }
    void write(u16, u8) noexcept override {}

    [[nodiscard]] bool check_twi_address(u8 sla_rw) const noexcept override {
        return (sla_rw >> 1U) == addr7_;
    }
    void on_twi_match(u8 sla_rw) noexcept override {
        selected_ = ((sla_rw >> 1U) == addr7_);
    }
    [[nodiscard]] bool twi_match_acked() const noexcept override { return selected_; }
    [[nodiscard]] bool on_twi_data(u8 data) noexcept override {
        if (!selected_) return false;
        received_.push_back(data);
        return true;
    }
    void on_twi_stop() noexcept override {
        if (selected_) {
            ++stop_count_;
            selected_ = false;
        }
    }

    [[nodiscard]] const std::vector<u8>& received() const noexcept { return received_; }
    [[nodiscard]] u32 stop_count() const noexcept { return stop_count_; }

private:
    u8 addr7_{0};
    bool selected_{false};
    u32 stop_count_{0};
    std::vector<u8> received_{};
};

// Golden CRC-8 (polynomial 0x07, init 0x00)
u8 ref_crc8(const std::vector<u8>& data) {
    u8 crc = 0x00U;
    for (u8 b : data) {
        crc ^= b;
        for (int i = 0; i < 8; ++i) {
            if (crc & 0x80U) {
                crc = static_cast<u8>((crc << 1U) ^ 0x07U);
            } else {
                crc = static_cast<u8>(crc << 1U);
            }
        }
    }
    return crc;
}

} // namespace

// ===========================================================================
// Domain A: Timers & PWM (Timer0 CTC + Timer1 Fast PWM Mode 14)
// ===========================================================================
TEST_CASE("Golden FW [A]: Timer0 CTC + Timer1 Fast PWM datasheet timing & duty cycle") {
    if (!get_toolchain().available()) {
        MESSAGE("SKIP: avr-gcc / avr-objcopy not found");
        return;
    }

    const char* fw = R"C(
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

typedef struct {
    volatile uint8_t  done;
    volatile uint8_t  t0_count;
    volatile uint8_t  t1_ovf_count;
    volatile uint8_t  reserved;
    volatile uint16_t t0_deltas[4];
    volatile uint16_t t0_last_tcnt1;
} Mailbox;

#define MB ((Mailbox*)0x0600)

ISR(TIMER0_COMPA_vect) {
    uint16_t now = TCNT1;
    uint8_t idx = MB->t0_count;
    if (idx > 0 && idx <= 4) {
        uint16_t prev = MB->t0_last_tcnt1;
        /* Timer1 wraps at ICR1 = 999 (period 1000 ticks at prescaler 8 = 8000 cycles).
           Timer0 CTC period is 250 * 64 = 16000 cycles = exactly 2 Timer1 periods. */
        int32_t d = (int32_t)now - (int32_t)prev;
        if (d < 0) d += 1000;
        MB->t0_deltas[idx - 1] = (uint16_t)d;
    }
    MB->t0_last_tcnt1 = now;
    MB->t0_count = (uint8_t)(idx + 1);
    if (MB->t0_count >= 5) {
        MB->done = 1;
    }
}

ISR(TIMER1_OVF_vect) {
    MB->t1_ovf_count++;
}

int main(void) {
    MB->done = 0;
    MB->t0_count = 0;
    MB->t1_ovf_count = 0;
    MB->t0_last_tcnt1 = 0;
    for (uint8_t i = 0; i < 4; ++i) MB->t0_deltas[i] = 0;

    /* PD6 (OC0A) and PB1 (OC1A) as outputs */
    DDRD |= (1 << PD6);
    DDRB |= (1 << PB1);

    /* Timer1 Fast PWM mode 14 (TOP = ICR1 = 999), prescaler 8 -> 8000 cycles/period (2 kHz)
       Non-inverting on OC1A (PB1), OCR1A = 249 -> duty = (249+1)/(999+1) = 25.0% */
    ICR1 = 999;
    OCR1A = 249;
    TCNT1 = 0;
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS11);
    TIMSK1 = (1 << TOIE1);

    /* Timer0 CTC (TOP = OCR0A = 249), prescaler 64 -> 250 * 64 = 16000 cycles/period (1 ms)
       Toggle OC0A (PD6) on compare match -> 500 Hz square wave */
    OCR0A = 249;
    TCNT0 = 0;
    TCCR0A = (1 << COM0A0) | (1 << WGM01);
    TCCR0B = (1 << CS01) | (1 << CS00);
    TIMSK0 = (1 << OCIE0A);

    sei();
    while (1) {
    }
}
)C";

    TempDir tmp("timers_pwm");
    std::string hex = compile_avr_firmware(tmp, "timers_pwm", fw);

    struct RunResult {
        u8 done{};
        u8 t0_count{};
        u8 t1_ovf_count{};
        double pb1_duty{};
        u32 oc0a_toggles{};
    };

    std::vector<RunResult> results;
    for (bool jit : execution_modes()) {
        CAPTURE(jit);
        auto m = load_atmega328p(hex, jit);

        // Let firmware initialize timers
        m->run(2000);

        // Measure exact PB1 (OC1A) duty cycle and PD6 (OC0A) toggles over
        // 5 complete Timer1 periods = 40,000 cycles.
        u64 pb1_high = 0;
        u64 total_cycles = 0;
        u8 prev_pd6 = m->pin_mux().get_state_by_address(kPIND, 6).drive_level ? 1U : 0U;
        u32 pd6_toggles = 0;
        const u64 sample_step = 40;
        const u64 measure_cycles = 40000;
        for (u64 c = 0; c < measure_cycles; c += sample_step) {
            m->run(sample_step);
            if (m->pin_mux().get_state_by_address(kPINB, 1).drive_level) {
                pb1_high += sample_step;
            }
            u8 cur_pd6 = m->pin_mux().get_state_by_address(kPIND, 6).drive_level ? 1U : 0U;
            if (cur_pd6 != prev_pd6) {
                ++pd6_toggles;
                prev_pd6 = cur_pd6;
            }
            total_cycles += sample_step;
        }

        // Run remaining time so Timer0 hits >= 5 compare matches (5 * 16000 = 80000 cycles)
        m->run(50000);

        RunResult r;
        r.done = read_u8(*m, kMailboxAddr + 0);
        r.t0_count = read_u8(*m, kMailboxAddr + 1);
        r.t1_ovf_count = read_u8(*m, kMailboxAddr + 2);
        r.pb1_duty = static_cast<double>(pb1_high) / static_cast<double>(total_cycles);
        r.oc0a_toggles = pd6_toggles;

        CHECK(r.done == 1);
        CHECK(r.t0_count >= 5);
        CHECK(r.t0_count <= 6);
        // Total elapsed = 92,000 cycles / 8,000 = 11.5 periods -> 11 overflows
        CHECK(r.t1_ovf_count >= 10);
        CHECK(r.t1_ovf_count <= 12);
        // Datasheet duty cycle = (249 + 1) / (999 + 1) = 0.250
        CHECK(r.pb1_duty == doctest::Approx(0.25).epsilon(0.02));
        // Over 40,000 cycles, Timer0 CTC (16,000 cycles) toggles OC0A 2 or 3 times
        CHECK(r.oc0a_toggles >= 2);
        CHECK(r.oc0a_toggles <= 3);

        results.push_back(r);
    }

    if (results.size() == 2) {
        CHECK(results[0].done == results[1].done);
        CHECK(results[0].t0_count == results[1].t0_count);
        CHECK(results[0].t1_ovf_count == results[1].t1_ovf_count);
        CHECK(results[0].oc0a_toggles == results[1].oc0a_toggles);
        CHECK(results[0].pb1_duty == doctest::Approx(results[1].pb1_duty).epsilon(0.005));
    }
}

// ===========================================================================
// Domain B1: USART0 TX/RX framing & RX ISR
// ===========================================================================
TEST_CASE("Golden FW [B1]: USART0 TX greeting + RX ISR echo transform") {
    if (!get_toolchain().available()) {
        MESSAGE("SKIP: avr-gcc / avr-objcopy not found");
        return;
    }

    const char* fw = R"C(
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

typedef struct {
    volatile uint8_t done;
    volatile uint8_t rx_count;
    volatile uint8_t rx_xor;
    volatile uint8_t rx_bytes[4];
} Mailbox;

#define MB ((Mailbox*)0x0600)

static void uart_tx(uint8_t b) {
    while (!(UCSR0A & (1 << UDRE0))) {}
    UDR0 = b;
}

ISR(USART_RX_vect) {
    uint8_t b = UDR0;
    uint8_t idx = MB->rx_count;
    if (idx < 4) {
        MB->rx_bytes[idx] = b;
    }
    MB->rx_xor ^= b;
    MB->rx_count = (uint8_t)(idx + 1);
    uart_tx((uint8_t)(b + 1));
    if (MB->rx_count >= 4) {
        MB->done = 1;
    }
}

int main(void) {
    MB->done = 0;
    MB->rx_count = 0;
    MB->rx_xor = 0;

    /* 9600 baud @ 16 MHz: UBRR0 = 16000000/(16*9600) - 1 = 103 */
    UBRR0H = 0;
    UBRR0L = 103;
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00); /* 8N1 */
    UCSR0B = (1 << TXEN0) | (1 << RXEN0) | (1 << RXCIE0);

    const char msg[] = "VIO\n";
    for (uint8_t i = 0; i < 4; ++i) {
        uart_tx((uint8_t)msg[i]);
    }

    sei();
    while (1) {
    }
}
)C";

    TempDir tmp("usart0");
    std::string hex = compile_avr_firmware(tmp, "usart0_e2e", fw);

    std::vector<std::pair<std::string, u8>> parity_results;
    for (bool jit : execution_modes()) {
        CAPTURE(jit);
        auto m = load_atmega328p(hex, jit);
        auto uarts = m->peripherals_of_type<Uart>();
        REQUIRE(!uarts.empty());
        Uart* uart = uarts.front();

        std::string tx_log;
        auto drain_tx = [&]() {
            u16 ch = 0;
            while (uart->consume_transmitted_byte(ch)) {
                tx_log.push_back(static_cast<char>(ch & 0xFFU));
            }
        };

        // Run long enough to finish sending "VIO\n" (4 chars * ~16667 cycles @ 9600 baud)
        for (int i = 0; i < 10; ++i) {
            m->run(12000);
            drain_tx();
        }
        CHECK(tx_log == "VIO\n");

        // Inject 4 bytes and let RX ISR receive + echo (b + 1)
        const std::string rx_input = "abc!";
        u8 expected_xor = 0;
        for (char c : rx_input) {
            u8 b = static_cast<u8>(c);
            expected_xor ^= b;
            REQUIRE(uart->inject_received_byte(b));
            for (int i = 0; i < 6; ++i) {
                m->run(10000);
                drain_tx();
            }
        }

        CHECK(read_u8(*m, kMailboxAddr + 0) == 1);
        CHECK(read_u8(*m, kMailboxAddr + 1) == 4);
        CHECK(read_u8(*m, kMailboxAddr + 2) == expected_xor);
        CHECK(read_u8(*m, kMailboxAddr + 3) == 'a');
        CHECK(read_u8(*m, kMailboxAddr + 4) == 'b');
        CHECK(read_u8(*m, kMailboxAddr + 5) == 'c');
        CHECK(read_u8(*m, kMailboxAddr + 6) == '!');
        CHECK(tx_log == "VIO\nbcd\"");

        parity_results.emplace_back(tx_log, read_u8(*m, kMailboxAddr + 2));
    }

    if (parity_results.size() == 2) {
        CHECK(parity_results[0] == parity_results[1]);
    }
}

// ===========================================================================
// Domain B2: SPI Master byte transfer (SPDR/SPSR SPIF)
// ===========================================================================
TEST_CASE("Golden FW [B2]: SPI master multi-byte transfer with MISO verification") {
    if (!get_toolchain().available()) {
        MESSAGE("SKIP: avr-gcc / avr-objcopy not found");
        return;
    }

    const char* fw = R"C(
#include <avr/io.h>
#include <stdint.h>

typedef struct {
    volatile uint8_t done;
    volatile uint8_t rx_xor;
    volatile uint8_t rx[4];
    volatile uint8_t spsr_after;
} Mailbox;

#define MB ((Mailbox*)0x0600)

static uint8_t spi_xfer(uint8_t data) {
    SPDR = data;
    while (!(SPSR & (1 << SPIF))) {}
    return SPDR;
}

int main(void) {
    MB->done = 0;
    MB->rx_xor = 0;

    /* PB2 (SS), PB3 (MOSI), PB5 (SCK) as outputs */
    DDRB |= (1 << PB2) | (1 << PB3) | (1 << PB5);
    PORTB |= (1 << PB2);

    /* Master mode, enable SPI, f_osc/16 (SPR0=1) */
    SPCR = (1 << SPE) | (1 << MSTR) | (1 << SPR0);

    const uint8_t tx[4] = { 0xA5, 0x3C, 0xF0, 0x0F };
    for (uint8_t i = 0; i < 4; ++i) {
        uint8_t r = spi_xfer(tx[i]);
        MB->rx[i] = r;
        MB->rx_xor ^= r;
    }
    MB->spsr_after = SPSR;
    MB->done = 1;
    while (1) {}
}
)C";

    TempDir tmp("spi");
    std::string hex = compile_avr_firmware(tmp, "spi_e2e", fw);

    const std::array<u8, 4> expected_tx = {0xA5, 0x3C, 0xF0, 0x0F};
    const std::array<u8, 4> miso_bytes  = {0x11, 0x22, 0x44, 0x88};
    const u8 expected_rx_xor = static_cast<u8>(0x11 ^ 0x22 ^ 0x44 ^ 0x88);

    std::vector<u8> parity_xor;
    for (bool jit : execution_modes()) {
        CAPTURE(jit);
        auto m = load_atmega328p(hex, jit);
        auto spis = m->peripherals_of_type<Spi>();
        REQUIRE(!spis.empty());
        Spi* spi = spis.front();

        std::vector<u8> seen_tx;
        bool was_busy = false;
        size_t miso_idx = 0;
        spi->inject_miso_byte(miso_bytes[0]);

        for (int step = 0; step < 500; ++step) {
            m->run(20);
            bool is_busy = spi->busy();
            if (was_busy && !is_busy) {
                seen_tx.push_back(spi->last_transmitted_byte());
                ++miso_idx;
                if (miso_idx < miso_bytes.size()) {
                    spi->inject_miso_byte(miso_bytes[miso_idx]);
                }
            }
            was_busy = is_busy;
            if (read_u8(*m, kMailboxAddr + 0) == 1) {
                break;
            }
        }

        CHECK(read_u8(*m, kMailboxAddr + 0) == 1);
        CHECK(seen_tx.size() == 4);
        for (size_t i = 0; i < 4 && i < seen_tx.size(); ++i) {
            CHECK(seen_tx[i] == expected_tx[i]);
        }
        CHECK(read_u8(*m, kMailboxAddr + 1) == expected_rx_xor);
        for (size_t i = 0; i < 4; ++i) {
            CHECK(read_u8(*m, static_cast<u16>(kMailboxAddr + 2 + i)) == miso_bytes[i]);
        }
        // SPIF (bit 7) must be cleared after reading SPSR then SPDR
        CHECK((read_u8(*m, kMailboxAddr + 6) & 0x80U) == 0);
        parity_xor.push_back(read_u8(*m, kMailboxAddr + 1));
    }

    if (parity_xor.size() == 2) {
        CHECK(parity_xor[0] == parity_xor[1]);
    }
}

// ===========================================================================
// Domain B3: TWI/I2C Master START/SLA+W/DATA/STOP status codes
// ===========================================================================
TEST_CASE("Golden FW [B3]: TWI master START/SLA+W/DATA/STOP exact TWSR status codes") {
    if (!get_toolchain().available()) {
        MESSAGE("SKIP: avr-gcc / avr-objcopy not found");
        return;
    }

    const char* fw = R"C(
#include <avr/io.h>
#include <stdint.h>

typedef struct {
    volatile uint8_t done;
    volatile uint8_t status[4];
} Mailbox;

#define MB ((Mailbox*)0x0600)

static uint8_t twi_wait(void) {
    while (!(TWCR & (1 << TWINT))) {}
    return (uint8_t)(TWSR & 0xF8);
}

int main(void) {
    MB->done = 0;
    for (uint8_t i = 0; i < 4; ++i) MB->status[i] = 0;

    /* 100 kHz SCL @ 16 MHz: TWBR = ((16000000/100000) - 16) / 2 = 72 */
    TWSR = 0x00;
    TWBR = 72;

    /* START */
    TWCR = (1 << TWINT) | (1 << TWSTA) | (1 << TWEN);
    MB->status[0] = twi_wait();

    /* SLA+W for 7-bit address 0x50 -> 0xA0 */
    TWDR = 0xA0;
    TWCR = (1 << TWINT) | (1 << TWEN);
    MB->status[1] = twi_wait();

    /* DATA byte 0: 0x42 */
    TWDR = 0x42;
    TWCR = (1 << TWINT) | (1 << TWEN);
    MB->status[2] = twi_wait();

    /* DATA byte 1: 0x99 */
    TWDR = 0x99;
    TWCR = (1 << TWINT) | (1 << TWEN);
    MB->status[3] = twi_wait();

    /* STOP */
    TWCR = (1 << TWINT) | (1 << TWSTO) | (1 << TWEN);
    MB->done = 1;
    while (1) {}
}
)C";

    TempDir tmp("twi");
    std::string hex = compile_avr_firmware(tmp, "twi_e2e", fw);

    std::vector<std::array<u8, 4>> status_runs;
    for (bool jit : execution_modes()) {
        CAPTURE(jit);
        auto m = load_atmega328p(hex, jit);
        auto slave_owned = std::make_unique<MockTwiSlave>(0x50);
        MockTwiSlave* slave = slave_owned.get();
        m->bus().attach_peripheral(*slave);
        m->add_peripheral(std::move(slave_owned));

        m->run(20000);

        CHECK(read_u8(*m, kMailboxAddr + 0) == 1);
        std::array<u8, 4> st = {
            read_u8(*m, kMailboxAddr + 1),
            read_u8(*m, kMailboxAddr + 2),
            read_u8(*m, kMailboxAddr + 3),
            read_u8(*m, kMailboxAddr + 4),
        };
        // Datasheet Table 22-2 (Master Transmitter Mode)
        CHECK(st[0] == 0x08); // START transmitted
        CHECK(st[1] == 0x18); // SLA+W transmitted, ACK received
        CHECK(st[2] == 0x28); // Data byte transmitted, ACK received
        CHECK(st[3] == 0x28); // Data byte transmitted, ACK received
        REQUIRE(slave->received().size() == 2);
        CHECK(slave->received()[0] == 0x42);
        CHECK(slave->received()[1] == 0x99);
        CHECK(slave->stop_count() >= 1);

        status_runs.push_back(st);
    }

    if (status_runs.size() == 2) {
        CHECK(status_runs[0] == status_runs[1]);
    }
}

// ===========================================================================
// Domain C: ADC (polling + ISR) & Analog Comparator (ACO + rising-edge ISR)
// ===========================================================================
TEST_CASE("Golden FW [C]: ADC polling & ISR conversion formula + Analog Comparator") {
    if (!get_toolchain().available()) {
        MESSAGE("SKIP: avr-gcc / avr-objcopy not found");
        return;
    }

    const char* fw = R"C(
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

typedef struct {
    volatile uint8_t  done;
    volatile uint8_t  adc_isr_count;
    volatile uint8_t  ac_isr_count;
    volatile uint8_t  aco_low;
    volatile uint16_t adc_val[4];
    volatile uint8_t  aco_high;
} Mailbox;

#define MB ((Mailbox*)0x0600)

ISR(ADC_vect) {
    MB->adc_val[3] = ADC;
    MB->adc_isr_count++;
}

ISR(ANALOG_COMP_vect) {
    MB->ac_isr_count++;
}

static uint16_t adc_read_poll(uint8_t ch) {
    ADMUX = (uint8_t)((1 << REFS0) | (ch & 0x07));
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {}
    return ADC;
}

int main(void) {
    MB->done = 0;
    MB->adc_isr_count = 0;
    MB->ac_isr_count = 0;
    MB->aco_low = 0;
    MB->aco_high = 0;

    /* AVcc = 5.0V ref, enable ADC, prescaler = 128 (125 kHz @ 16 MHz) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);

    MB->adc_val[0] = adc_read_poll(0);
    MB->adc_val[1] = adc_read_poll(1);
    MB->adc_val[2] = adc_read_poll(2);

    /* Sample channel 3 via ADC conversion-complete ISR */
    ADMUX = (1 << REFS0) | 3;
    ADCSRA |= (1 << ADIE);
    sei();
    ADCSRA |= (1 << ADSC);
    while (MB->adc_isr_count == 0) {}

    /* Analog Comparator: enable rising-edge interrupt (ACIS1=1, ACIS0=1) */
    ACSR = (1 << ACIE) | (1 << ACIS1) | (1 << ACIS0);
    MB->aco_low = (ACSR & (1 << ACO)) ? 1 : 0;
    MB->done = 1;

    while (1) {
        MB->aco_high = (ACSR & (1 << ACO)) ? 1 : 0;
    }
}
)C";

    TempDir tmp("adc_ac");
    std::string hex = compile_avr_firmware(tmp, "adc_ac_e2e", fw);

    const std::array<double, 4> vin = {0.0, 1.25, 2.5, 3.75};
    constexpr double kVref = 5.0;
    std::array<u16, 4> expected_adc{};
    for (size_t i = 0; i < 4; ++i) {
        expected_adc[i] = static_cast<u16>((vin[i] / kVref) * 1024.0);
    }

    std::vector<std::array<u16, 4>> adc_runs;
    for (bool jit : execution_modes()) {
        CAPTURE(jit);
        auto m = load_atmega328p(hex, jit);
        for (u8 ch = 0; ch < 4; ++ch) {
            m->analog_signal_bank().set_voltage(ch, vin[ch]);
        }

        auto acs = m->peripherals_of_type<AnalogComparator>();
        REQUIRE(!acs.empty());
        AnalogComparator* ac = acs.front();
        // Start with AIN0 (1.0V) < AIN1 (2.5V) -> ACO = 0
        ac->set_negative_input_voltage(2.5);
        ac->set_positive_input_voltage(1.0);

        m->run(25000);

        CHECK(read_u8(*m, kMailboxAddr + 0) == 1);
        CHECK(read_u8(*m, kMailboxAddr + 1) == 1);
        std::array<u16, 4> got{};
        for (size_t i = 0; i < 4; ++i) {
            got[i] = read_u16_le(*m, static_cast<u16>(kMailboxAddr + 4 + i * 2));
            CHECK(got[i] == expected_adc[i]);
        }
        CHECK(read_u8(*m, kMailboxAddr + 3) == 0); // aco_low == 0
        CHECK(read_u8(*m, kMailboxAddr + 2) == 0); // no rising edge yet

        // Drive AIN0 above AIN1 (4.0V > 2.5V) -> rising edge on ACO triggers ISR
        ac->set_positive_input_voltage(4.0);
        m->run(500);
        CHECK(read_u8(*m, kMailboxAddr + 12) == 1); // aco_high == 1
        CHECK(read_u8(*m, kMailboxAddr + 2) == 1);  // ac_isr_count == 1

        adc_runs.push_back(got);
    }

    if (adc_runs.size() == 2) {
        CHECK(adc_runs[0] == adc_runs[1]);
    }
}

// ===========================================================================
// Domain D: Interrupts, Sleep (IDLE & PWR_DOWN) & Watchdog Timer
// ===========================================================================
TEST_CASE("Golden FW [D]: Sleep IDLE/PWR_DOWN wake via Timer0/INT0/PCINT0/WDT & ISR order") {
    if (!get_toolchain().available()) {
        MESSAGE("SKIP: avr-gcc / avr-objcopy not found");
        return;
    }

    const char* fw = R"C(
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>
#include <avr/wdt.h>
#include <stdint.h>

typedef struct {
    volatile uint8_t done;
    volatile uint8_t log_len;
    volatile uint8_t log[8];
    volatile uint8_t stage;
    volatile uint8_t t0_ticks;
    volatile uint8_t wdt_fired;
} Mailbox;

#define MB ((Mailbox*)0x0600)

static void log_event(uint8_t ev) {
    uint8_t i = MB->log_len;
    if (i < 8) {
        MB->log[i] = ev;
        MB->log_len = (uint8_t)(i + 1);
    }
}

ISR(TIMER0_OVF_vect) {
    MB->t0_ticks++;
    if (MB->stage == 1) {
        log_event(0x01); /* Timer0 wake from IDLE */
        TIMSK0 = 0;      /* stop further Timer0 OVF noise */
    }
}

ISR(INT0_vect) {
    log_event(0x02); /* INT0 wake from PWR_DOWN */
}

ISR(PCINT0_vect) {
    log_event(0x03); /* PCINT0 wake from PWR_DOWN */
}

ISR(WDT_vect) {
    MB->wdt_fired = 1;
    log_event(0x04); /* WDT interrupt wake from PWR_DOWN */
}

int main(void) {
    MCUSR = 0;
    wdt_disable();

    MB->done = 0;
    MB->log_len = 0;
    MB->stage = 0;
    MB->t0_ticks = 0;
    MB->wdt_fired = 0;

    /* Inputs with pull-ups for PD2 (INT0) and PB0 (PCINT0) */
    DDRD &= (uint8_t)~(1 << PD2);
    PORTD |= (1 << PD2);
    DDRB &= (uint8_t)~(1 << PB0);
    PORTB |= (1 << PB0);

    /* Stage 1: IDLE sleep woken by Timer0 overflow (prescaler 8 -> 2048 cycles) */
    MB->stage = 1;
    TCNT0 = 0;
    TCCR0A = 0;
    TCCR0B = (1 << CS01);
    TIMSK0 = (1 << TOIE0);
    set_sleep_mode(SLEEP_MODE_IDLE);
    sei();
    sleep_enable();
    sleep_cpu();
    sleep_disable();

    /* Stage 2: PWR_DOWN sleep woken by INT0 falling edge on PD2 */
    MB->stage = 2;
    EICRA = (1 << ISC01); /* falling edge */
    EIFR = (1 << INTF0);
    EIMSK = (1 << INT0);
    set_sleep_mode(SLEEP_MODE_PWR_DOWN);
    sleep_enable();
    sleep_cpu();
    sleep_disable();
    EIMSK = 0;

    /* Stage 3: PWR_DOWN sleep woken by PCINT0 change on PB0 */
    MB->stage = 3;
    PCIFR = (1 << PCIF0);
    PCMSK0 = (1 << PCINT0);
    PCICR = (1 << PCIE0);
    set_sleep_mode(SLEEP_MODE_PWR_DOWN);
    sleep_enable();
    sleep_cpu();
    sleep_disable();
    PCICR = 0;

    /* Stage 4: PWR_DOWN sleep woken by WDT interrupt mode (WDIE=1, ~16ms) */
    MB->stage = 4;
    WDTCSR = (1 << WDCE) | (1 << WDE);
    WDTCSR = (1 << WDIE); /* interrupt only, 16 ms prescaler */
    set_sleep_mode(SLEEP_MODE_PWR_DOWN);
    sleep_enable();
    sleep_cpu();
    sleep_disable();
    WDTCSR = (1 << WDCE) | (1 << WDE);
    WDTCSR = 0;

    MB->done = 1;
    while (1) {}
}
)C";

    TempDir tmp("sleep_wdt");
    std::string hex = compile_avr_firmware(tmp, "sleep_wdt_e2e", fw);

    std::vector<std::array<u8, 4>> log_runs;
    for (bool jit : execution_modes()) {
        CAPTURE(jit);
        auto m = load_atmega328p(hex, jit);

        // Ensure PD2 starts high and PB0 starts high (matching pull-up)
        m->bus().propagate_external_pin_change(kPIND, 2, PinLevel::high);
        m->bus().propagate_external_pin_change(kPINB, 0, PinLevel::high);

        // Stage 1: run past Timer0 OVF wake from IDLE (~2048 cycles)
        m->run(10000);
        CHECK(read_u8(*m, kMailboxAddr + 10) == 2); // now waiting in stage 2 (PWR_DOWN)
        CHECK(read_u8(*m, kMailboxAddr + 2) == 0x01);

        // Stage 2: assert falling edge on PD2 (INT0)
        m->bus().propagate_external_pin_change(kPIND, 2, PinLevel::low);
        m->run(2000);
        CHECK(read_u8(*m, kMailboxAddr + 10) == 3); // now waiting in stage 3 (PWR_DOWN)
        CHECK(read_u8(*m, kMailboxAddr + 3) == 0x02);

        // Stage 3: toggle PB0 (PCINT0)
        m->bus().propagate_external_pin_change(kPINB, 0, PinLevel::low);
        m->run(2000);
        CHECK(read_u8(*m, kMailboxAddr + 10) == 4); // now waiting in stage 4 (PWR_DOWN + WDT)
        CHECK(read_u8(*m, kMailboxAddr + 4) == 0x03);

        // Stage 4: advance past WDT 16ms timeout (~256k-300k cycles)
        m->run(400000);
        CHECK(read_u8(*m, kMailboxAddr + 0) == 1);
        CHECK(read_u8(*m, kMailboxAddr + 12) == 1); // wdt_fired == 1
        CHECK(read_u8(*m, kMailboxAddr + 1) == 4);  // exactly 4 events logged
        std::array<u8, 4> seq = {
            read_u8(*m, kMailboxAddr + 2),
            read_u8(*m, kMailboxAddr + 3),
            read_u8(*m, kMailboxAddr + 4),
            read_u8(*m, kMailboxAddr + 5),
        };
        CHECK(seq[0] == 0x01); // Timer0 OVF wake from IDLE
        CHECK(seq[1] == 0x02); // INT0 wake from PWR_DOWN
        CHECK(seq[2] == 0x03); // PCINT0 wake from PWR_DOWN
        CHECK(seq[3] == 0x04); // WDT interrupt wake from PWR_DOWN
        log_runs.push_back(seq);
    }

    if (log_runs.size() == 2) {
        CHECK(log_runs[0] == log_runs[1]);
    }
}

// ===========================================================================
// Domain E: EEPROM (timed EEMPE->EEPE multi-byte write) & PROGMEM (LPM)
// ===========================================================================
TEST_CASE("Golden FW [E]: EEPROM timed EEMPE->EEPE multi-byte write/read + PROGMEM LPM CRC8") {
    if (!get_toolchain().available()) {
        MESSAGE("SKIP: avr-gcc / avr-objcopy not found");
        return;
    }

    const char* fw = R"C(
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <stdint.h>

typedef struct {
    volatile uint8_t done;
    volatile uint8_t pgm_crc;
    volatile uint8_t ee_crc;
    volatile uint8_t match;
    volatile uint8_t ee_read[12];
} Mailbox;

#define MB ((Mailbox*)0x0600)

static const uint8_t kLut[12] PROGMEM = {
    0x10, 0x23, 0x45, 0x67, 0x89, 0xAB,
    0xCD, 0xEF, 0x5A, 0xA5, 0x3C, 0xC3
};

static uint8_t crc8_update(uint8_t crc, uint8_t b) {
    crc ^= b;
    for (uint8_t i = 0; i < 8; ++i) {
        crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
    }
    return crc;
}

static void ee_write_byte(uint16_t addr, uint8_t val) {
    while (EECR & (1 << EEPE)) {}
    EEAR = addr;
    EEDR = val;
    cli();
    EECR |= (1 << EEMPE);
    EECR |= (1 << EEPE);
    sei();
}

static uint8_t ee_read_byte(uint16_t addr) {
    while (EECR & (1 << EEPE)) {}
    EEAR = addr;
    EECR |= (1 << EERE);
    return EEDR;
}

int main(void) {
    MB->done = 0;
    MB->match = 1;

    uint8_t pgm_crc = 0;
    for (uint8_t i = 0; i < 12; ++i) {
        uint8_t v = pgm_read_byte(&kLut[i]);
        pgm_crc = crc8_update(pgm_crc, v);
        ee_write_byte((uint16_t)(0x0020 + i), v);
    }
    /* Wait for final write to finish */
    while (EECR & (1 << EEPE)) {}

    uint8_t ee_crc = 0;
    for (uint8_t i = 0; i < 12; ++i) {
        uint8_t v = ee_read_byte((uint16_t)(0x0020 + i));
        MB->ee_read[i] = v;
        ee_crc = crc8_update(ee_crc, v);
        if (v != pgm_read_byte(&kLut[i])) {
            MB->match = 0;
        }
    }

    MB->pgm_crc = pgm_crc;
    MB->ee_crc = ee_crc;
    MB->done = 1;
    while (1) {}
}
)C";

    TempDir tmp("eeprom_pgm");
    std::string hex = compile_avr_firmware(tmp, "eeprom_pgm_e2e", fw);

    const std::vector<u8> expected_lut = {
        0x10, 0x23, 0x45, 0x67, 0x89, 0xAB,
        0xCD, 0xEF, 0x5A, 0xA5, 0x3C, 0xC3
    };
    const u8 expected_crc = ref_crc8(expected_lut);

    std::vector<std::pair<u8, u8>> crc_runs;
    for (bool jit : execution_modes()) {
        CAPTURE(jit);
        auto m = load_atmega328p(hex, jit);
        // 12 EEPROM writes * ~54,400 cycles (~3.4ms each) = ~650k cycles max; give generous budget
        m->run(1000000);

        CHECK(read_u8(*m, kMailboxAddr + 0) == 1);
        CHECK((read_u8(*m, kEECR) & 0x02U) == 0); // EEPE cleared
        CHECK(read_u8(*m, kMailboxAddr + 1) == expected_crc);
        CHECK(read_u8(*m, kMailboxAddr + 2) == expected_crc);
        CHECK(read_u8(*m, kMailboxAddr + 3) == 1);
        for (size_t i = 0; i < 12; ++i) {
            CHECK(read_u8(*m, static_cast<u16>(kMailboxAddr + 4 + i)) == expected_lut[i]);
        }
        crc_runs.emplace_back(read_u8(*m, kMailboxAddr + 1), read_u8(*m, kMailboxAddr + 2));
    }

    if (crc_runs.size() == 2) {
        CHECK(crc_runs[0] == crc_runs[1]);
    }
}
