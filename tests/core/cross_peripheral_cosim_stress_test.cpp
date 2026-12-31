#include "doctest.h"

#include "vioavr/core/adc.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/devices/atmega4809.hpp"
#include "vioavr/core/digital_threshold.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/pin_map.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/timer16.hpp"
#include "vioavr/core/timer8.hpp"
#include "vioavr/core/uart.hpp"
#include "vioavr/core/viospice.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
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
// Toolchain discovery & RAII temp dir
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
        path_ = fs::temp_directory_path() / ("vioavr_cosim_stress_" + tag + "_" + std::to_string(pid));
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
                                 const char* mcu = "atmega328p",
                                 const std::string& extra_flags = "") {
    const auto& tc = get_toolchain();
    if (!tc.available()) return {};

    const fs::path src_path = tmp.path() / (name + ".c");
    const fs::path elf_path = tmp.path() / (name + ".elf");
    const fs::path hex_path = tmp.path() / (name + ".hex");
    const fs::path err_path = tmp.path() / (name + ".err");

    {
        std::ofstream ofs(src_path, std::ios::binary | std::ios::trunc);
        REQUIRE(ofs.good());
        ofs << c_source;
    }

    std::string cc_cmd = "\"" + tc.gcc + "\" -mmcu=" + mcu + " -Os -DF_CPU=16000000UL "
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

std::vector<bool> execution_modes() {
#ifdef VIOAVR_HAVE_JIT
    return {false, true};
#else
    return {false};
#endif
}

u8 read_u8(MemoryBus& bus, u16 addr) { return bus.read_data(addr); }

u16 read_u16_le(MemoryBus& bus, u16 addr) {
    const u16 lo = bus.read_data(addr);
    const u16 hi = bus.read_data(static_cast<u16>(addr + 1U));
    return static_cast<u16>(lo | (hi << 8U));
}

void write_u16_le(MemoryBus& bus, u16 addr, u16 val) {
    bus.write_data(addr, static_cast<u8>(val & 0xFFU));
    bus.write_data(static_cast<u16>(addr + 1U), static_cast<u8>((val >> 8U) & 0xFFU));
}

// ATmega328P register addresses
constexpr u16 kPINB   = 0x23U;
constexpr u16 kDDRB   = 0x24U;
constexpr u16 kPORTB  = 0x25U;
constexpr u16 kPIND   = 0x29U;
constexpr u16 kDDRD   = 0x2AU;
constexpr u16 kPORTD  = 0x2BU;
constexpr u16 kTIFR0  = 0x35U;
constexpr u16 kTIFR1  = 0x36U;
constexpr u16 kPCIFR  = 0x3BU;
constexpr u16 kEIFR   = 0x3CU;
constexpr u16 kEIMSK  = 0x3DU;
constexpr u16 kTCCR0A = 0x44U;
constexpr u16 kTCCR0B = 0x45U;
constexpr u16 kTCNT0  = 0x46U;
constexpr u16 kEICRA  = 0x69U;
constexpr u16 kPCICR  = 0x68U;
constexpr u16 kPCMSK0 = 0x6BU;
constexpr u16 kTIMSK0 = 0x6EU;
constexpr u16 kTIMSK1 = 0x6FU;
constexpr u16 kADCSRA = 0x7AU;
constexpr u16 kADMUX  = 0x7CU;
constexpr u16 kTCCR1A = 0x80U;
constexpr u16 kTCCR1B = 0x81U;
constexpr u16 kOCR1AL = 0x88U;

// Mailbox SRAM base (ATmega328P SRAM = 0x0100..0x08FF)
constexpr u16 kMailbox = 0x0600U;

} // namespace

// ===========================================================================
// (a) Closed-Loop PWM -> Analog RC Plant -> ADC Feedback
// ===========================================================================

TEST_CASE("Stress(a): Closed-loop Timer1 Fast PWM -> RC plant -> ADC feedback with Interpreter/JIT parity") {
    if (!get_toolchain().available()) {
        MESSAGE("Skipping closed-loop PWM-RC-ADC test (avr-gcc unavailable)");
        return;
    }

    TempDir tmp("pwm_rc_adc");
    const std::string fw_src = R"(
#include <avr/io.h>
#include <stdint.h>

// Mailbox at 0x0600
// [0..1] target_adc (host-writable)
// [2..3] last_adc
// [4]    last_ocr1a
// [5]    iter_count (low byte)
// [6..7] total_iters
volatile uint16_t* const target_adc  = (volatile uint16_t*)0x0600;
volatile uint16_t* const last_adc    = (volatile uint16_t*)0x0602;
volatile uint8_t*  const last_ocr1a  = (volatile uint8_t*)0x0604;
volatile uint16_t* const total_iters = (volatile uint16_t*)0x0606;

int main(void) {
    // OC1A = PB1 output
    DDRB |= (1 << PB1);
    // Timer1: 8-bit Fast PWM (WGM12|WGM10), non-inverting OC1A (COM1A1), clk/1 (CS10)
    TCCR1A = (1 << COM1A1) | (1 << WGM10);
    TCCR1B = (1 << WGM12) | (1 << CS10);
    OCR1A  = 0;

    // ADC0, AVcc ref (REFS0), prescaler /8 (fast enough for tight sim)
    ADMUX  = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS1) | (1 << ADPS0);

    int32_t integ = 0;
    *last_adc = 0;
    *last_ocr1a = 0;
    *total_iters = 0;

    for (;;) {
        // Trigger single ADC conversion on ADC0
        ADCSRA |= (1 << ADSC);
        while (ADCSRA & (1 << ADSC)) {}
        uint16_t sample = ADC;
        *last_adc = sample;

        int32_t tgt = (int32_t)(*target_adc);
        int32_t err = tgt - (int32_t)sample;

        integ += err;
        if (integ > 16320) integ = 16320;
        if (integ < 0) integ = 0;

        // PI control: u = (err / 4) + (integ / 64)
        int32_t u = (err >> 2) + (integ >> 6);
        if (u < 0) u = 0;
        if (u > 255) u = 255;

        OCR1A = (uint8_t)u;
        *last_ocr1a = (uint8_t)u;
        *total_iters = (uint16_t)(*total_iters + 1);
    }
}
)";

    const std::string hex_path = compile_avr_firmware(tmp, "pwm_rc_adc", fw_src);
    constexpr double kVcc = 5.0;
    constexpr double kTau = 8.0e-5;    // 80 us RC time constant (5 * PWM period of 16 us)
    constexpr double kDt  = 1.0e-6;    // 1 us co-sim macro-step (16 cycles @ 16 MHz)
    constexpr int kSettleSteps = 1200; // 1.2 ms total (>15*tau)

    struct Result {
        double v_final {0.0};
        double v_ripple_pp {0.0};
        u16 last_adc {0};
        u8 last_ocr1a {0};
        u16 total_iters {0};
        double v_step_final {0.0};
    };

    auto run_sim = [&](bool enable_jit) -> Result {
        VioSpice sim(devices::atmega328p);
        sim.set_frequency(16000000.0);
        sim.set_operating_voltage(kVcc);
        sim.add_pin_mapping("PORTB", 1, 10, "OC1A");
        REQUIRE(sim.load_hex(hex_path));
        sim.reset();
        sim.cpu().enable_jit(enable_jit);

        // Set initial target = 2.50 V => 512 counts
        write_u16_le(sim.bus(), kMailbox, 512U);

        double vc = 0.0;
        double v_min_tail = 1e9;
        double v_max_tail = -1e9;

        for (int step = 0; step < kSettleSteps; ++step) {
            // Advance MCU by dt
            sim.step_duration(kDt);
            // Sample OC1A digital output voltage
            const PinLevel lvl = sim.get_pin_level(10);
            const double v_pwm = (lvl == PinLevel::high) ? kVcc : 0.0;
            // Exact zero-order-hold RC update: Vc(t+dt) = Vpwm + (Vc - Vpwm) * exp(-dt/tau)
            const double alpha = std::exp(-kDt / kTau);
            vc = v_pwm + (vc - v_pwm) * alpha;
            REQUIRE(std::isfinite(vc));
            sim.set_external_voltage(0, vc);

            if (step >= kSettleSteps - 250) {
                v_min_tail = std::min(v_min_tail, vc);
                v_max_tail = std::max(v_max_tail, vc);
            }
        }

        Result r;
        r.v_final = vc;
        r.v_ripple_pp = v_max_tail - v_min_tail;
        r.last_adc = read_u16_le(sim.bus(), kMailbox + 2U);
        r.last_ocr1a = read_u8(sim.bus(), kMailbox + 4U);
        r.total_iters = read_u16_le(sim.bus(), kMailbox + 6U);

        // Dynamic target step: 2.50 V -> 3.75 V (768 counts)
        write_u16_le(sim.bus(), kMailbox, 768U);
        for (int step = 0; step < 800; ++step) {
            sim.step_duration(kDt);
            const PinLevel lvl = sim.get_pin_level(10);
            const double v_pwm = (lvl == PinLevel::high) ? kVcc : 0.0;
            const double alpha = std::exp(-kDt / kTau);
            vc = v_pwm + (vc - v_pwm) * alpha;
            REQUIRE(std::isfinite(vc));
            sim.set_external_voltage(0, vc);
        }
        r.v_step_final = vc;
        return r;
    };

    const auto modes = execution_modes();
    Result interp = run_sim(false);
    CHECK(interp.total_iters > 20);
    // Steady-state accuracy around 2.50 V
    CHECK(interp.v_final == doctest::Approx(2.50).epsilon(0.18));
    CHECK(interp.v_final >= 2.0);
    CHECK(interp.v_final <= 3.0);
    // Bounded ripple (physical RC low-pass attenuates 62.5 kHz PWM)
    CHECK(interp.v_ripple_pp >= 0.0);
    CHECK(interp.v_ripple_pp < 1.5);
    // Duty cycle should be near ~127-128 for 2.5V/5.0V
    CHECK(interp.last_ocr1a >= 95);
    CHECK(interp.last_ocr1a <= 165);
    // Step response tracks upward toward 3.75 V
    CHECK(interp.v_step_final > interp.v_final + 0.5);
    CHECK(interp.v_step_final == doctest::Approx(3.75).epsilon(0.25));

    if (modes.size() > 1) {
        Result jit = run_sim(true);
        CHECK(jit.total_iters > 20);
        // Both Interpreter and JIT regulate stably to 2.50 V and track the 3.75 V step.
        // Note: under 16-cycle co-sim macro-steps, JIT executes whole basic blocks before
        // checking cycle_budget_limit, so minor block-boundary phase shift can occur when
        // sampling the 62.5 kHz PWM waveform.
        CHECK(jit.v_final == doctest::Approx(2.50).epsilon(0.25));
        CHECK(jit.v_step_final == doctest::Approx(3.75).epsilon(0.25));
        CHECK(std::abs(jit.v_final - interp.v_final) < 0.25);
        CHECK(std::abs(jit.v_step_final - interp.v_step_final) < 0.25);
        CHECK(std::abs(static_cast<int>(jit.last_ocr1a) - static_cast<int>(interp.last_ocr1a)) <= 15);
        CHECK(std::abs(static_cast<int>(jit.total_iters) - static_cast<int>(interp.total_iters)) <= 6);
    }
}

// ===========================================================================
// (b) Analog/Digital Pin Boundary & Co-Sim Bridge Accuracy
// ===========================================================================

TEST_CASE("Stress(b): PinMux modes, peripheral overrides, Schmitt thresholds, and capacitive pin loading") {
    SUBCASE("PinMux GPIO modes, pullup suppression, peripheral overrides, and reset cleanup") {
        PinMux pm(4);
        pm.register_port(kPINB, 1);

        int cb_count = 0;
        PinState last_cb{};
        pm.set_callback([&](u8 port, u8 bit, const PinState& st) {
            if (port == 1 && bit == 1) {
                ++cb_count;
                last_cb = st;
            }
        });

        // Default: INPUT (hi-Z)
        auto st = pm.get_state_by_address(kPINB, 1);
        CHECK(st.owner == PinOwner::gpio);
        CHECK_FALSE(st.is_output);
        CHECK_FALSE(st.pullup_enabled);

        // INPUT_PULLUP
        pm.update_pin_by_address(kPINB, 1, PinOwner::gpio, false, false, true, false);
        st = pm.get_state_by_address(kPINB, 1);
        CHECK_FALSE(st.is_output);
        CHECK(st.pullup_enabled);
        CHECK(cb_count >= 1);

        // PUD suppresses pullup
        pm.update_pullup_suppressed(true);
        st = pm.get_state_by_address(kPINB, 1);
        CHECK_FALSE(st.pullup_enabled);
        pm.update_pullup_suppressed(false);
        st = pm.get_state_by_address(kPINB, 1);
        CHECK(st.pullup_enabled);

        // OUTPUT_HIGH / OUTPUT_LOW
        pm.update_pin_by_address(kPINB, 1, PinOwner::gpio, true, true, false, false);
        st = pm.get_state_by_address(kPINB, 1);
        CHECK(st.is_output);
        CHECK(st.drive_level);
        pm.update_pin_by_address(kPINB, 1, PinOwner::gpio, true, false, false, false);
        st = pm.get_state_by_address(kPINB, 1);
        CHECK(st.is_output);
        CHECK_FALSE(st.drive_level);

        // Peripheral override: Timer/PWM claims pin over GPIO
        CHECK(pm.claim_pin_by_address(kPINB, 1, PinOwner::timer));
        pm.update_pin_by_address(kPINB, 1, PinOwner::timer, true, true, false, false);
        st = pm.get_state_by_address(kPINB, 1);
        CHECK(st.owner == PinOwner::timer);
        CHECK(st.is_output);
        CHECK(st.drive_level);

        // Lower-priority GPIO update must not clobber Timer output
        pm.update_pin_by_address(kPINB, 1, PinOwner::gpio, true, false, false, false);
        st = pm.get_state_by_address(kPINB, 1);
        CHECK(st.owner == PinOwner::timer);
        CHECK(st.drive_level);

        // Higher-priority TWI wired-AND override
        CHECK(pm.claim_pin_by_address(kPINB, 1, PinOwner::twi));
        pm.update_pin_by_address(kPINB, 1, PinOwner::twi, true, true, true, true);
        st = pm.get_state_by_address(kPINB, 1);
        CHECK(st.owner == PinOwner::twi);
        CHECK(st.is_wired_and);
        // GPIO drives LOW while TWI is wired-AND HIGH -> composite drive_level must be LOW
        CHECK_FALSE(st.drive_level);

        // Release TWI -> back to Timer HIGH
        pm.release_pin_by_address(kPINB, 1, PinOwner::twi);
        st = pm.get_state_by_address(kPINB, 1);
        CHECK(st.owner == PinOwner::timer);
        CHECK(st.drive_level);

        // Analog voltage update + NaN/Inf/negative sanitization
        pm.update_analog_pin_by_address(kPINB, 1, PinOwner::adc, 2.75);
        st = pm.get_state_by_address(kPINB, 1);
        CHECK(std::isfinite(st.voltage));
        CHECK(st.voltage == doctest::Approx(2.75));

        pm.update_analog_pin_by_address(kPINB, 1, PinOwner::adc, std::numeric_limits<double>::quiet_NaN());
        CHECK(std::isfinite(pm.get_state_by_address(kPINB, 1).voltage));
        pm.update_analog_pin_by_address(kPINB, 1, PinOwner::adc, std::numeric_limits<double>::infinity());
        CHECK(std::isfinite(pm.get_state_by_address(kPINB, 1).voltage));
        pm.update_analog_pin_by_address(kPINB, 1, PinOwner::adc, -3.5);
        CHECK(pm.get_state_by_address(kPINB, 1).voltage >= 0.0);

        // Restore valid non-zero voltage and suppress pullups, then reset()
        pm.update_analog_pin_by_address(kPINB, 1, PinOwner::adc, 3.3);
        pm.update_pullup_suppressed(true);
        pm.reset();
        st = pm.get_state_by_address(kPINB, 1);
        CHECK(st.owner == PinOwner::gpio);
        CHECK_FALSE(st.is_output);
        CHECK_FALSE(st.drive_level);
        CHECK_FALSE(st.pullup_enabled);
        CHECK_FALSE(st.is_wired_and);
        CHECK(st.voltage == 0.0);
        // After reset, enabling pullup must not be suppressed
        pm.update_pin_by_address(kPINB, 1, PinOwner::gpio, false, false, true, false);
        CHECK(pm.get_state_by_address(kPINB, 1).pullup_enabled);
        (void)last_cb;
    }

    SUBCASE("Schmitt-trigger V_IL/V_IH hysteresis and NaN/Inf clamping on GPIO & AnalogSignalBank") {
        // Pure function check
        DigitalThresholdConfig cfg{0.3, 0.6, false};
        CHECK_FALSE(apply_schmitt_threshold(false, 0.0, cfg));
        CHECK_FALSE(apply_schmitt_threshold(false, 0.3, cfg));
        CHECK_FALSE(apply_schmitt_threshold(false, 0.45, cfg)); // holds LOW
        CHECK_FALSE(apply_schmitt_threshold(false, 0.59, cfg)); // still LOW
        CHECK(apply_schmitt_threshold(false, 0.60, cfg));       // trips HIGH
        CHECK(apply_schmitt_threshold(true, 0.45, cfg));        // holds HIGH
        CHECK(apply_schmitt_threshold(true, 0.31, cfg));        // still HIGH
        CHECK_FALSE(apply_schmitt_threshold(true, 0.30, cfg));  // trips LOW

        // Full VioSpice bridge check
        VioSpice sim(devices::atmega328p);
        sim.set_operating_voltage(5.0);
        sim.add_pin_mapping("PORTD", 2, 2, "PD2");
        u16 loop[] = { 0xCFFF }; // RJMP .
        sim.bus().load_flash(loop);
        sim.reset();

        const double vcc = sim.bus().device().operating_voltage_v;
        const double v_il = sim.bus().device().vil_factor * vcc;
        const double v_ih = sim.bus().device().vih_factor * vcc;
        const double v_mid = 0.5 * (v_il + v_ih);

        // Rising edge
        sim.set_external_voltage_to_digital(2, 0.0);
        CHECK((sim.bus().read_data(kPIND) & (1U << 2)) == 0U);
        sim.set_external_voltage_to_digital(2, v_mid);
        CHECK((sim.bus().read_data(kPIND) & (1U << 2)) == 0U); // hysteresis holds LOW
        sim.set_external_voltage_to_digital(2, v_ih + 0.05);
        CHECK((sim.bus().read_data(kPIND) & (1U << 2)) != 0U); // trips HIGH

        // Falling edge
        sim.set_external_voltage_to_digital(2, v_mid);
        CHECK((sim.bus().read_data(kPIND) & (1U << 2)) != 0U); // hysteresis holds HIGH
        sim.set_external_voltage_to_digital(2, v_il - 0.05);
        CHECK((sim.bus().read_data(kPIND) & (1U << 2)) == 0U); // trips LOW

        // Out-of-range & non-finite safety
        sim.set_external_voltage_to_digital(2, 12.0); // clamped to Vcc -> HIGH
        CHECK((sim.bus().read_data(kPIND) & (1U << 2)) != 0U);
        sim.set_external_voltage_to_digital(2, -5.0); // clamped to 0 -> LOW
        CHECK((sim.bus().read_data(kPIND) & (1U << 2)) == 0U);
        sim.set_external_voltage_to_digital(2, std::numeric_limits<double>::quiet_NaN());
        sim.set_external_voltage_to_digital(2, std::numeric_limits<double>::infinity());
        sim.set_external_voltage_to_digital(2, -std::numeric_limits<double>::infinity());
        CHECK((sim.bus().read_data(kPIND) & (1U << 2)) == 0U);

        // AnalogSignalBank non-finite/negative sanitization
        auto& bank = sim.analog_signal_bank();
        bank.set_voltage(3, 2.5);
        CHECK(bank.voltage(3) == doctest::Approx(2.5));
        bank.set_voltage(3, std::numeric_limits<double>::quiet_NaN());
        CHECK(bank.voltage(3) == 0.0);
        bank.set_voltage(3, std::numeric_limits<double>::infinity());
        CHECK(bank.voltage(3) == 0.0);
        bank.set_voltage(3, -1.25);
        CHECK(bank.voltage(3) == 0.0);

        // Direct GpioPort::set_input_voltage NaN sanitization
        Machine m(devices::atmega328p);
        auto* portd = m.get_port("PORTD");
        REQUIRE(portd != nullptr);
        portd->set_input_voltage(2, 1.0);
        CHECK((m.bus().read_data(kPIND) & (1U << 2)) != 0U);
        portd->set_input_voltage(2, std::numeric_limits<double>::quiet_NaN());
        // After NaN input, reading PIND must remain deterministic and valid (clamped to 0 -> LOW)
        CHECK((m.bus().read_data(kPIND) & (1U << 2)) == 0U);
    }

    SUBCASE("Capacitive pin loading RC edge transition") {
        // Model a 10 kOhm / 100 pF capacitive load (tau = 1 us) driven by PD3 output into PD2 input
        VioSpice sim(devices::atmega328p);
        sim.set_frequency(16000000.0);
        sim.set_operating_voltage(5.0);
        sim.add_pin_mapping("PORTD", 3, 3, "DRV");
        sim.add_pin_mapping("PORTD", 2, 2, "SENSE");
        u16 loop[] = { 0xCFFF }; // RJMP .
        sim.bus().load_flash(loop);
        sim.reset();

        sim.bus().write_data(kDDRD, 0x08U);  // PD3 output, PD2 input
        sim.bus().write_data(kPORTD, 0x08U); // PD3 HIGH

        constexpr double kVcc = 5.0;
        constexpr double kTau = 1.0e-6; // 1 us
        constexpr double kDt  = 1.0e-7; // 100 ns
        double v_cap = 0.0;
        bool saw_high = false;
        int high_step = -1;

        for (int i = 0; i < 40; ++i) {
            const double v_drv = (sim.get_pin_level(3) == PinLevel::high) ? kVcc : 0.0;
            v_cap = v_drv + (v_cap - v_drv) * std::exp(-kDt / kTau);
            REQUIRE(std::isfinite(v_cap));
            sim.set_external_voltage_to_digital(2, v_cap);
            sim.step_duration(kDt);
            if (!saw_high && (sim.bus().read_data(kPIND) & (1U << 2)) != 0U) {
                saw_high = true;
                high_step = i;
            }
        }
        CHECK(saw_high);
        // For V_IH factor ~0.6 => -ln(1 - 0.6) * tau = 0.916 us => step ~8..12
        CHECK(high_step >= 5);
        CHECK(high_step <= 20);

        // Drive LOW and verify discharging edge
        sim.bus().write_data(kPORTD, 0x00U);
        bool saw_low = false;
        for (int i = 0; i < 40; ++i) {
            const double v_drv = (sim.get_pin_level(3) == PinLevel::high) ? kVcc : 0.0;
            v_cap = v_drv + (v_cap - v_drv) * std::exp(-kDt / kTau);
            REQUIRE(std::isfinite(v_cap));
            sim.set_external_voltage_to_digital(2, v_cap);
            sim.step_duration(kDt);
            if ((sim.bus().read_data(kPIND) & (1U << 2)) == 0U) {
                saw_low = true;
                break;
            }
        }
        CHECK(saw_low);
    }
}

// ===========================================================================
// (c) Multi-Peripheral Interrupt Storm & Priority Ordering
// ===========================================================================

TEST_CASE("Stress(c): Multi-peripheral interrupt storm, vector priority order, determinism & Interpreter/JIT parity") {
    if (!get_toolchain().available()) {
        MESSAGE("Skipping interrupt storm test (avr-gcc unavailable)");
        return;
    }

    TempDir tmp("irq_storm");
    const std::string fw_src = R"(
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

// Mailbox at 0x0600:
// [0..31]  first 32 logged ISR vector IDs
// [32]     log write index
// [33]     total ISR count (sat at 255)
// [34]     cnt_int0
// [35]     cnt_pcint0
// [36]     cnt_t1compa
// [37]     cnt_t0ovf
// [38]     cnt_usart_rx
// [39]     cnt_adc
// [40]     phase_done
volatile uint8_t* const log_buf      = (volatile uint8_t*)0x0600;
volatile uint8_t* const log_idx      = (volatile uint8_t*)0x0620;
volatile uint8_t* const total_cnt    = (volatile uint8_t*)0x0621;
volatile uint8_t* const cnt_int0     = (volatile uint8_t*)0x0622;
volatile uint8_t* const cnt_pcint0   = (volatile uint8_t*)0x0623;
volatile uint8_t* const cnt_t1compa  = (volatile uint8_t*)0x0624;
volatile uint8_t* const cnt_t0ovf    = (volatile uint8_t*)0x0625;
volatile uint8_t* const cnt_usart_rx = (volatile uint8_t*)0x0626;
volatile uint8_t* const cnt_adc      = (volatile uint8_t*)0x0627;
volatile uint8_t* const phase_done   = (volatile uint8_t*)0x0628;

static inline void record(uint8_t vec_id) {
    uint8_t i = *log_idx;
    if (i < 32) {
        log_buf[i] = vec_id;
        *log_idx = (uint8_t)(i + 1);
    }
    if (*total_cnt < 255) {
        *total_cnt = (uint8_t)(*total_cnt + 1);
    }
}

ISR(INT0_vect)         { *cnt_int0     = (uint8_t)(*cnt_int0 + 1);     record(1);  }
ISR(PCINT0_vect)       { *cnt_pcint0   = (uint8_t)(*cnt_pcint0 + 1);   record(3);  }
ISR(TIMER1_COMPA_vect) { *cnt_t1compa  = (uint8_t)(*cnt_t1compa + 1);  record(11); }
ISR(TIMER0_OVF_vect)   { *cnt_t0ovf    = (uint8_t)(*cnt_t0ovf + 1);    record(16); }
ISR(USART_RX_vect)     { (void)UDR0; *cnt_usart_rx = (uint8_t)(*cnt_usart_rx + 1); record(18); }
ISR(ADC_vect)          { (void)ADC;  *cnt_adc      = (uint8_t)(*cnt_adc + 1);      record(21); }

int main(void) {
    cli();
    for (uint8_t i = 0; i < 41; ++i) ((volatile uint8_t*)0x0600)[i] = 0;

    // Enable INT0 (rising edge), PCINT0 (PB0)
    EICRA  = (1 << ISC01) | (1 << ISC00);
    EIMSK  = (1 << INT0);
    PCICR  = (1 << PCIE0);
    PCMSK0 = (1 << PCINT0);

    // Timer1 CTC compare (fast enough for storm, slow enough not to starve low-priority IRQs)
    TCCR1A = 0;
    TCCR1B = (1 << WGM12) | (1 << CS10);
    OCR1A  = 1500;
    TIMSK1 = (1 << OCIE1A);

    // Timer0 overflow clk/8
    TCCR0A = 0;
    TCCR0B = (1 << CS01);
    TIMSK0 = (1 << TOIE0);

    // USART RX interrupt enabled
    UCSR0B = (1 << RXEN0) | (1 << RXCIE0);

    // ADC free-running-ish fast conversion + interrupt
    ADMUX  = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADIE) | (1 << ADATE) | (1 << ADPS1) | (1 << ADPS0) | (1 << ADSC);

    // Wait while host sets multiple pending flags or lets them accumulate, then sei()
    // Signal host via phase_done = 1 after a short delay loop
    for (volatile uint16_t d = 0; d < 200; ++d) {}
    *phase_done = 1;
    sei();

    for (;;) {
        __asm__ __volatile__("nop");
    }
}
)";

    const std::string hex_path = compile_avr_firmware(tmp, "irq_storm", fw_src);

    struct StormResult {
        std::array<u8, 32> log{};
        u8 log_idx{0};
        u8 total_cnt{0};
        u8 cnt_int0{0};
        u8 cnt_pcint0{0};
        u8 cnt_t1compa{0};
        u8 cnt_t0ovf{0};
        u8 cnt_usart_rx{0};
        u8 cnt_adc{0};
        u64 cycles{0};
    };

    auto run_storm = [&](bool enable_jit) -> StormResult {
        auto machine = Machine::create_for_device("atmega328p");
        REQUIRE(machine != nullptr);
        auto image = HexImageLoader::load_file(hex_path, machine->bus().device());
        machine->bus().load_image(image);
        machine->reset();
        machine->cpu().enable_jit(enable_jit);

        auto& bus = machine->bus();
        auto uarts = machine->peripherals_of_type<Uart>();
        REQUIRE(!uarts.empty());
        Uart* uart = uarts[0];

        // Run until firmware finishes setup & delay loop, right before sei()
        bool injected_priority_burst = false;
        for (int i = 0; i < 6000; ++i) {
            machine->step();
            if (!injected_priority_burst && read_u8(bus, kMailbox + 40U) == 1U) {
                // Clear all timer/ext flags first, then latch all 6 simultaneously while I=0
                bus.write_data(kEIFR, 0x01U);
                bus.write_data(kPCIFR, 0x01U);
                bus.write_data(kTIFR1, 0x02U);
                bus.write_data(kTIFR0, 0x01U);
                // Re-raise them directly via external stimuli / peripheral APIs
                bus.propagate_external_pin_change(kPIND, 2, PinLevel::low);
                bus.propagate_external_pin_change(kPIND, 2, PinLevel::high); // INT0 rising
                bus.propagate_external_pin_change(kPINB, 0, PinLevel::low);
                bus.propagate_external_pin_change(kPINB, 0, PinLevel::high); // PCINT0 change
                uart->inject_received_byte(0xA5U);                           // USART RX
                bus.tick_peripherals(1U);
                CHECK((bus.read_data(kEIFR) & 0x01U) != 0U);
                CHECK((bus.read_data(kPCIFR) & 0x01U) != 0U);
                injected_priority_burst = true;
                break;
            }
        }
        REQUIRE(injected_priority_burst);

        // Now run storm for 4000 instructions with periodic external IRQ stimuli
        for (int i = 0; i < 4000; ++i) {
            if (i % 500 == 250) {
                bus.propagate_external_pin_change(kPIND, 2, PinLevel::low);
                bus.propagate_external_pin_change(kPIND, 2, PinLevel::high);
                bus.propagate_external_pin_change(kPINB, 0, (i % 1000 == 250) ? PinLevel::low : PinLevel::high);
                uart->inject_received_byte(static_cast<u8>(i & 0xFF));
            }
            machine->step();
        }

        StormResult res;
        for (size_t i = 0; i < 32; ++i) {
            res.log[i] = read_u8(bus, static_cast<u16>(kMailbox + i));
        }
        res.log_idx      = read_u8(bus, kMailbox + 32U);
        res.total_cnt    = read_u8(bus, kMailbox + 33U);
        res.cnt_int0     = read_u8(bus, kMailbox + 34U);
        res.cnt_pcint0   = read_u8(bus, kMailbox + 35U);
        res.cnt_t1compa  = read_u8(bus, kMailbox + 36U);
        res.cnt_t0ovf    = read_u8(bus, kMailbox + 37U);
        res.cnt_usart_rx = read_u8(bus, kMailbox + 38U);
        res.cnt_adc      = read_u8(bus, kMailbox + 39U);
        res.cycles       = machine->cpu().cycles();
        return res;
    };

    const StormResult r1 = run_storm(false);
    const StormResult r2 = run_storm(false);

    // Zero starvation: every interrupt source must have fired
    CHECK(r1.cnt_int0 >= 1);
    CHECK(r1.cnt_pcint0 >= 1);
    CHECK(r1.cnt_t1compa >= 1);
    CHECK(r1.cnt_t0ovf >= 1);
    CHECK(r1.cnt_usart_rx >= 1);
    CHECK(r1.cnt_adc >= 1);
    CHECK(r1.log_idx == 32);

    // Priority ordering: INT0 (vec 1) must be serviced first when simultaneously pending
    CHECK(r1.log[0] == 1);
    // And PCINT0 (vec 3) must precede lower-priority vectors (11, 16, 18, 21) in the initial burst
    int pos_pcint0 = -1;
    int pos_usart  = -1;
    for (int i = 0; i < 8; ++i) {
        if (r1.log[i] == 3 && pos_pcint0 < 0) pos_pcint0 = i;
        if (r1.log[i] == 18 && pos_usart < 0) pos_usart = i;
    }
    CHECK(pos_pcint0 >= 0);
    if (pos_pcint0 >= 0 && pos_usart >= 0) {
        CHECK(pos_pcint0 < pos_usart);
    }

    // Cycle-exact determinism across repeated runs
    CHECK(r1.cycles == r2.cycles);
    CHECK(r1.total_cnt == r2.total_cnt);
    CHECK(r1.cnt_int0 == r2.cnt_int0);
    CHECK(r1.cnt_pcint0 == r2.cnt_pcint0);
    CHECK(r1.cnt_t1compa == r2.cnt_t1compa);
    CHECK(r1.cnt_t0ovf == r2.cnt_t0ovf);
    CHECK(r1.cnt_usart_rx == r2.cnt_usart_rx);
    CHECK(r1.cnt_adc == r2.cnt_adc);
    CHECK(r1.log == r2.log);

    // Interpreter == JIT parity
    if (execution_modes().size() > 1) {
        const StormResult rj = run_storm(true);
        CHECK(rj.cycles == r1.cycles);
        CHECK(rj.total_cnt == r1.total_cnt);
        CHECK(rj.cnt_int0 == r1.cnt_int0);
        CHECK(rj.cnt_pcint0 == r1.cnt_pcint0);
        CHECK(rj.cnt_t1compa == r1.cnt_t1compa);
        CHECK(rj.cnt_t0ovf == r1.cnt_t0ovf);
        CHECK(rj.cnt_usart_rx == r1.cnt_usart_rx);
        CHECK(rj.cnt_adc == r1.cnt_adc);
        CHECK(rj.log == r1.log);
    }
}

// ===========================================================================
// (d) AVR8X Cross-Peripheral Chain & Reset-Isolation Stress
// ===========================================================================

TEST_CASE("Stress(d): AVR8X EVSYS->CCL->ADC chain & repeated reset isolation across Classic + AVR8X") {
    SUBCASE("ATmega4809 EVSYS -> CCL -> ADC chain across repeated resets") {
        Machine machine(devices::atmega4809);
        auto& bus = machine.bus();
        u16 loop[] = { 0xCFFF }; // RJMP .
        bus.load_flash(loop);

        constexpr u16 kTCA0_BASE           = 0x0A00U;
        constexpr u16 kEVSYS_CHANNEL0      = 0x0190U;
        constexpr u16 kEVSYS_CHANNEL1      = 0x0191U;
        constexpr u16 kEVSYS_USER_CCL_LUT0 = 0x01A0U;
        constexpr u16 kEVSYS_USER_ADC0     = 0x01A8U;
        constexpr u16 kCCL_CTRLA           = 0x01C0U;
        constexpr u16 kCCL_LUT0_CTRLA      = 0x01C8U;
        constexpr u16 kCCL_LUT0_CTRLB      = 0x01C9U;
        constexpr u16 kCCL_LUT0_TRUTH      = 0x01CBU;
        constexpr u16 kADC0_BASE           = 0x0600U;
        constexpr u16 kPORTA_DIR           = 0x0400U;
        constexpr u16 kPORTA_OUT           = 0x0404U;

        auto configure_chain = [&](u8 truth) {
            bus.write_data(kEVSYS_CHANNEL0, 128U);     // TCA0_OVF
            bus.write_data(kEVSYS_USER_CCL_LUT0, 1U);  // CH0
            bus.write_data(kEVSYS_CHANNEL1, 16U);      // CCL_LUT0
            bus.write_data(kEVSYS_USER_ADC0, 2U);      // CH1
            bus.write_data(kCCL_CTRLA, 0x01U);
            bus.write_data(kCCL_LUT0_CTRLA, 0x01U);
            bus.write_data(kCCL_LUT0_CTRLB, 0x03U);    // EVENTA
            bus.write_data(kCCL_LUT0_TRUTH, truth);
            bus.write_data(kADC0_BASE + 0x00U, 0x01U); // ENABLE
            bus.write_data(kADC0_BASE + 0x09U, 0x01U); // STARTEI
            bus.write_data(kADC0_BASE + 0x06U, 0x00U); // AIN0
            bus.write_data(kTCA0_BASE + 0x26U, 10U);   // PER low
            bus.write_data(kTCA0_BASE + 0x27U, 0U);    // PER high
            bus.write_data(kTCA0_BASE + 0x00U, 0x01U); // ENABLE
        };

        for (int iter = 0; iter < 5; ++iter) {
            machine.reset();
            // Verify zero stale state right after reset
            CHECK(machine.cpu().cycles() == 0U);
            CHECK(machine.cpu().program_counter() == 0U);
            CHECK(bus.read_data(kPORTA_DIR) == 0U);
            CHECK(bus.read_data(kPORTA_OUT) == 0U);
            CHECK((bus.read_data(kADC0_BASE + 0x0BU) & 0x01U) == 0U);
            CHECK(bus.read_data(kTCA0_BASE + 0x00U) == 0U);
            CHECK(bus.read_data(kCCL_CTRLA) == 0U);

            // Alternate pass-through (0xAA) and blocked (0x00)
            const u8 truth = (iter % 2 == 0) ? 0xAAU : 0x00U;
            configure_chain(truth);

            // Dirty GPIO too
            bus.write_data(kPORTA_DIR, 0xFFU);
            bus.write_data(kPORTA_OUT, 0x5AU);
            machine.pin_mux().update_analog_pin_by_address(0x0408U, 0, PinOwner::adc, 2.2);

            for (int s = 0; s < 200; ++s) machine.step();

            if (truth == 0xAAU) {
                CHECK((bus.read_data(kADC0_BASE + 0x0BU) & 0x01U) == 0x01U);
            } else {
                CHECK((bus.read_data(kADC0_BASE + 0x0BU) & 0x01U) == 0U);
            }
        }
        // Final reset check
        machine.reset();
        CHECK((bus.read_data(kADC0_BASE + 0x0BU) & 0x01U) == 0U);
        CHECK(bus.read_data(kPORTA_DIR) == 0U);
        CHECK(bus.read_data(kPORTA_OUT) == 0U);
    }

    SUBCASE("ATmega328P repeated reset isolation (CPU, Timers, ADC, PinMux, PCINT shared state)") {
        VioSpice sim(devices::atmega328p);
        sim.add_pin_mapping("PORTB", 0, 0, "PB0");
        sim.add_pin_mapping("PORTB", 1, 1, "PB1");
        u16 loop[] = { 0xCFFF }; // RJMP .
        sim.bus().load_flash(loop);

        for (int iter = 0; iter < 5; ++iter) {
            sim.reset();
            auto& bus = sim.bus();

            CHECK(sim.cpu().cycles() == 0U);
            CHECK(sim.cpu().program_counter() == 0U);
            CHECK(sim.cpu().sreg() == 0U);
            CHECK(bus.read_data(kDDRB) == 0U);
            CHECK(bus.read_data(kPORTB) == 0U);
            CHECK(bus.read_data(kTCCR0B) == 0U);
            CHECK(bus.read_data(kTCCR1B) == 0U);
            CHECK(bus.read_data(kTIMSK0) == 0U);
            CHECK(bus.read_data(kTIMSK1) == 0U);
            CHECK(bus.read_data(kTIFR0) == 0U);
            CHECK(bus.read_data(kTIFR1) == 0U);
            CHECK(bus.read_data(kADCSRA) == 0U);
            CHECK(bus.read_data(kPCIFR) == 0U);
            CHECK(bus.read_data(kEIFR) == 0U);
            CHECK(sim.get_pin_level(0) == PinLevel::low);
            CHECK(sim.get_pin_level(1) == PinLevel::low);

            // Dirty everything (keep I=0 so latched PCIFR remains observable until reset)
            sim.cpu().set_sreg(0x7FU);
            sim.cpu().write_register(16, static_cast<u8>(0x30U + iter));
            bus.write_data(kDDRB, 0x02U);
            bus.write_data(kPORTB, 0x02U);
            bus.write_data(kPCICR, 0x01U);
            bus.write_data(kPCMSK0, 0x01U);
            bus.write_data(kTCCR0B, 0x01U);
            bus.write_data(kTIMSK0, 0x01U);
            bus.write_data(kTCCR1B, 0x01U);
            bus.write_data(kTIMSK1, 0x02U);
            bus.write_data(kOCR1AL, 20U);
            bus.write_data(kADCSRA, 0x87U);
            bus.write_data(kADMUX, 0x40U);
            sim.set_external_pin(0, PinLevel::high); // Latch PCINT0 flag in shared state

            for (int s = 0; s < 300; ++s) sim.step_duration(1.0e-6);
            CHECK(sim.cpu().cycles() > 0U);
            CHECK((bus.read_data(kPCIFR) & 0x01U) != 0U);
        }
        // Final reset must clear PCIFR and all peripheral state
        sim.reset();
        CHECK((sim.bus().read_data(kPCIFR) & 0x01U) == 0U);
        CHECK(sim.cpu().snapshot().gpr[16] == 0U);
    }
}

// ===========================================================================
// (e) Co-Sim Timestep & Multi-MCU Boundary Stress
// ===========================================================================

TEST_CASE("Stress(e): Co-sim timestep boundaries, snapshot rollback, and dual-MCU bridge coupling") {
    SUBCASE("VioSpice step_duration & set_frequency boundary robustness") {
        VioSpice sim(devices::atmega328p);
        sim.set_frequency(16000000.0);
        u16 loop[] = { 0xCFFF }; // RJMP . (2 cycles)
        sim.bus().load_flash(loop);
        sim.reset();

        // Non-positive / non-finite durations must be safely ignored
        sim.step_duration(0.0);
        CHECK(sim.cpu().cycles() == 0U);
        sim.step_duration(-1.0e-3);
        CHECK(sim.cpu().cycles() == 0U);
        sim.step_duration(std::numeric_limits<double>::quiet_NaN());
        CHECK(sim.cpu().cycles() == 0U);
        sim.step_duration(std::numeric_limits<double>::infinity());
        CHECK(sim.cpu().cycles() == 0U);
        sim.step_duration(-std::numeric_limits<double>::infinity());
        CHECK(sim.cpu().cycles() == 0U);

        // Non-finite frequency (+inf, -inf, NaN) must be safely ignored without clearing override
        sim.set_frequency(16000000.0);
        sim.set_frequency(std::numeric_limits<double>::infinity());
        sim.step_duration(1.0e-6);
        CHECK(sim.frequency() == doctest::Approx(16000000.0));

        sim.set_frequency(-std::numeric_limits<double>::infinity());
        CHECK(sim.frequency() == doctest::Approx(16000000.0));

        sim.set_frequency(std::numeric_limits<double>::quiet_NaN());
        CHECK(sim.frequency() == doctest::Approx(16000000.0));

        // Sub-cycle accumulation: 1e-9 s = 0.016 cycles @ 16 MHz -> 100 steps = 1.6 cycles
        sim.set_frequency(16000000.0);
        sim.reset();
        for (int i = 0; i < 100; ++i) {
            sim.step_duration(1.0e-9);
        }
        const u64 after_sub = sim.cpu().cycles();
        CHECK(after_sub >= 1U);
        CHECK(after_sub <= 4U);

        // Large timestep: 1 ms = 16000 cycles
        const u64 before_large = sim.cpu().cycles();
        sim.step_duration(1.0e-3);
        const u64 after_large = sim.cpu().cycles();
        CHECK(after_large >= before_large + 15990U);
        CHECK(after_large <= before_large + 16010U);
    }

    SUBCASE("VioSpice snapshot save/restore rollback determinism") {
        VioSpice sim(devices::atmega328p);
        sim.set_frequency(16000000.0);
        sim.add_pin_mapping("PORTB", 0, 0, "PB0");
        u16 loop[] = { 0xCFFF }; // RJMP .
        sim.bus().load_flash(loop);
        sim.reset();

        sim.bus().write_data(kDDRB, 0x01U);
        sim.bus().write_data(kPORTB, 0x01U);
        sim.bus().write_data(kMailbox, 0x42U);
        sim.step_duration(10.0e-6);

        const auto snap = sim.save_snapshot();
        const u64 snap_cycles = sim.cpu().cycles();

        // Perturb state and advance
        sim.bus().write_data(kPORTB, 0x00U);
        sim.bus().write_data(kMailbox, 0x99U);
        sim.cpu().write_register(17, 0xEEU);
        sim.step_duration(25.0e-6);
        CHECK(sim.cpu().cycles() > snap_cycles);
        CHECK(sim.bus().read_data(kMailbox) == 0x99U);

        // Restore snapshot and verify exact state rollback
        sim.restore_snapshot(snap);
        CHECK(sim.cpu().cycles() == snap_cycles);
        CHECK(sim.bus().read_data(kMailbox) == 0x42U);
        CHECK(sim.cpu().snapshot().gpr[17] == snap.cpu.gpr[17]);
    }

    SUBCASE("Dual-MCU co-simulation bridge coupling") {
        if (!get_toolchain().available()) {
            MESSAGE("Skipping dual-MCU bridge test (avr-gcc unavailable)");
            return;
        }

        TempDir tmp("dual_mcu");
        const std::string master_src = R"(
#include <avr/io.h>
#include <stdint.h>
int main(void) {
    DDRB |= (1 << PB0);
    // Allow slave MCU to finish C runtime startup and enable PCINT0
    for (volatile uint16_t d = 0; d < 200; ++d) {}
    for (uint8_t k = 0; k < 4; ++k) {
        PORTB ^= (1 << PB0);
        for (volatile uint16_t d = 0; d < 200; ++d) {}
    }
    for (;;) {}
}
)";
        const std::string slave_src = R"(
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>
volatile uint8_t* const edge_count = (volatile uint8_t*)0x0600;
ISR(PCINT0_vect) {
    *edge_count = (uint8_t)(*edge_count + 1);
    PORTB ^= (1 << PB5);
}
int main(void) {
    *edge_count = 0;
    DDRB |= (1 << PB5);
    PCICR  = (1 << PCIE0);
    PCMSK0 = (1 << PCINT0);
    sei();
    for (;;) {}
}
)";

        const std::string master_hex = compile_avr_firmware(tmp, "master", master_src);
        const std::string slave_hex  = compile_avr_firmware(tmp, "slave", slave_src);

        VioSpice master(devices::atmega328p);
        VioSpice slave(devices::atmega328p);
        master.set_frequency(16000000.0);
        slave.set_frequency(16000000.0);
        master.add_pin_mapping("PORTB", 0, 100, "M_TX");
        slave.add_pin_mapping("PORTB", 0, 200, "S_RX");
        slave.add_pin_mapping("PORTB", 5, 205, "S_ECHO");

        REQUIRE(master.load_hex(master_hex));
        REQUIRE(slave.load_hex(slave_hex));
        master.reset();
        slave.reset();

        PinLevel last_m = master.get_pin_level(100);
        int bridge_edges = 0;
        constexpr double kDt = 1.0e-6;
        for (int i = 0; i < 1200; ++i) {
            master.step_duration(kDt);
            const PinLevel cur_m = master.get_pin_level(100);
            if (cur_m != last_m) {
                last_m = cur_m;
                ++bridge_edges;
                slave.set_external_pin(200, cur_m);
            }
            slave.step_duration(kDt);
        }

        const u8 slave_edge_count = read_u8(slave.bus(), kMailbox);
        CHECK(bridge_edges == 4);
        CHECK(slave_edge_count == 4);
    }
}
