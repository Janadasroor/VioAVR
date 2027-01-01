#pragma once

#include "vioavr/core/machine.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/uart.hpp"
#include "vioavr/core/uart8x.hpp"
#include "vioavr/core/adc.hpp"
#include "vioavr/core/adc8x.hpp"
#include "vioavr/core/analog_signal_bank.hpp"

#include "ansi.hpp"
#include "args.hpp"

#include <iostream>
#include <string>
#include <vector>
#include <optional>
#include <sstream>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cerrno>
#include <limits>

using namespace vioavr::core;

// ── Data structures ──

struct TimedStimulus {
    u64 at_cycle;
    std::function<void(Machine&)> apply;
};

struct StimulusConfig {
    std::vector<TimedStimulus> timed_stimuli;
    std::vector<u8> pending_uart_bytes;  // UART RX bytes buffered until UART is ready
    size_t uart_progress = 0;            // how many bytes from pending_uart_bytes have been injected
};

// ── Parsing ──

static bool parse_strict_u64(const std::string& s, u64& out) {
    if (s.empty()) return false;
    u64 val = 0;
    for (unsigned char c : s) {
        if (!std::isdigit(c)) return false;
        const u64 digit = static_cast<u64>(c - '0');
        if (val > (std::numeric_limits<u64>::max() - digit) / 10ULL) return false;
        val = val * 10ULL + digit;
    }
    out = val;
    return true;
}

static bool parse_strict_cycles(const std::string& s, u64& out) {
    if (s.empty()) return false;
    std::string num = s;
    u64 mult = 1ULL;
    const char last = num.back();
    if (last == 'k' || last == 'K') {
        mult = 1000ULL;
        num.pop_back();
    } else if (last == 'm' || last == 'M') {
        mult = 1'000'000ULL;
        num.pop_back();
    }
    u64 base = 0;
    if (!parse_strict_u64(num, base)) return false;
    if (base > std::numeric_limits<u64>::max() / mult) return false;
    out = base * mult;
    return true;
}

static bool parse_strict_double(const std::string& s, double& out) {
    if (s.empty() || std::isspace(static_cast<unsigned char>(s.front()))) return false;
    errno = 0;
    char* end = nullptr;
    const double val = std::strtod(s.c_str(), &end);
    if (errno == ERANGE || end != s.c_str() + s.size() || !std::isfinite(val)) return false;
    out = val;
    return true;
}

// Parse --pin PORTB.3=1 or PORTB.3=0 or PORTB.3=1@50000
// Comma-separated: --pin PORTB.3=1,PORTC.0=0@10000
// Port name can be "PORTB" or just "B"
static std::optional<std::pair<std::string, u8>> parse_pin_spec(const std::string& spec) {
    auto dot = spec.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= spec.size()) return std::nullopt;
    std::string port_name = spec.substr(0, dot);
    for (char& ch : port_name) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    if (port_name.size() == 1 && port_name[0] >= 'A' && port_name[0] <= 'Z') {
        port_name = "PORT" + port_name;
    } else if (port_name.size() == 2 && port_name[0] == 'P' &&
               port_name[1] >= 'A' && port_name[1] <= 'Z') {
        port_name = std::string("PORT") + port_name[1];
    } else if (port_name.size() == 5 && port_name.substr(0, 4) == "PORT" &&
               port_name[4] >= 'A' && port_name[4] <= 'Z') {
        // Already canonical PORTX
    } else {
        return std::nullopt;
    }
    std::string bit_str = spec.substr(dot + 1);
    u64 bit = 0;
    if (!parse_strict_u64(bit_str, bit) || bit > 7) return std::nullopt;
    return {{port_name, static_cast<u8>(bit)}};
}

// Parse --adc 0=2.5 or 1=1.8@100000
// Comma-separated: --adc 0=2.5,1=1.8@50000
static bool parse_stimulus_flag(const std::string& key, const std::string& value, StimulusConfig& config) {
    if (key == "pin") {
        // Parse comma-separated pin stimuli
        std::istringstream ss(value);
        std::string item;
        while (std::getline(ss, item, ',')) {
            // Format: PORTB.3=1[@cycle]
            auto at_pos = item.find('@');
            u64 at_cycle = 0;
            std::string core = (at_pos != std::string::npos) ? item.substr(0, at_pos) : item;
            if (at_pos != std::string::npos) {
                if (!parse_strict_cycles(item.substr(at_pos + 1), at_cycle)) {
                    std::cerr << "  Invalid --pin cycle: " << item.substr(at_pos + 1) << "\n";
                    return false;
                }
            }
            auto eq_pos = core.find('=');
            if (eq_pos == std::string::npos) {
                std::cerr << "  Invalid --pin format: " << item << " (expected PORT.X=0|1)\n";
                return false;
            }
            std::string pin_spec = core.substr(0, eq_pos);
            std::string val_str = core.substr(eq_pos + 1);
            if (val_str != "0" && val_str != "1") {
                std::cerr << "  Invalid --pin value: " << val_str << " (expected 0 or 1)\n";
                return false;
            }
            const int level = (val_str == "1") ? 1 : 0;
            auto pin = parse_pin_spec(pin_spec);
            if (!pin) {
                std::cerr << "  Invalid --pin spec: " << pin_spec << " (expected PORT.X)\n";
                return false;
            }
            config.timed_stimuli.push_back({at_cycle, [pin, level](Machine& m) {
                auto* port = m.get_port(pin->first);
                if (!port) {
                    std::cerr << "  Unknown port: " << pin->first << "\n";
                    return;
                }
                m.bus().propagate_external_pin_change(
                    port->pin_address(), pin->second,
                    level ? PinLevel::high : PinLevel::low);
            }});
        }
        return true;
    }
    else if (key == "adc") {
        std::istringstream ss(value);
        std::string item;
        while (std::getline(ss, item, ',')) {
            auto at_pos = item.find('@');
            u64 at_cycle = 0;
            std::string core = (at_pos != std::string::npos) ? item.substr(0, at_pos) : item;
            if (at_pos != std::string::npos) {
                if (!parse_strict_cycles(item.substr(at_pos + 1), at_cycle)) {
                    std::cerr << "  Invalid --adc cycle: " << item.substr(at_pos + 1) << "\n";
                    return false;
                }
            }
            auto eq_pos = core.find('=');
            if (eq_pos == std::string::npos) {
                std::cerr << "  Invalid --adc format: " << item << " (expected channel=voltage)\n";
                return false;
            }
            u64 channel = 0;
            if (!parse_strict_u64(core.substr(0, eq_pos), channel) || channel > 127) {
                std::cerr << "  Invalid ADC channel: " << core.substr(0, eq_pos) << "\n";
                return false;
            }
            double voltage = 0.0;
            if (!parse_strict_double(core.substr(eq_pos + 1), voltage)) {
                std::cerr << "  Invalid ADC voltage: " << core.substr(eq_pos + 1) << "\n";
                return false;
            }
            config.timed_stimuli.push_back({at_cycle, [channel, voltage](Machine& m) {
                // Set voltage on analog signal bank (for modern ADCs)
                m.analog_signal_bank().set_voltage(
                    static_cast<u8>(channel), voltage);
                // Also try classic Adc directly
                auto adcs = m.peripherals_of_type<Adc>();
                for (auto* adc : adcs) {
                    adc->set_channel_voltage(static_cast<u8>(channel), voltage);
                }
            }});
        }
        return true;
    }
    else if (key == "uart-rx") {
        // Parse hex string: 48656C6C6F → bytes [0x48, 0x65, 0x6C, 0x6C, 0x6F]
        std::string hex = value;
        hex.erase(std::remove_if(hex.begin(), hex.end(), [](unsigned char c) {
            return std::isspace(c) != 0;
        }), hex.end());
        if (hex.size() % 2 != 0) {
            std::cerr << "  Invalid --uart-rx hex string (must have even length)\n";
            return false;
        }
        std::vector<u8> parsed;
        parsed.reserve(hex.size() / 2);
        for (size_t i = 0; i + 1 < hex.size(); i += 2) {
            const unsigned char c0 = static_cast<unsigned char>(hex[i]);
            const unsigned char c1 = static_cast<unsigned char>(hex[i + 1]);
            if (!std::isxdigit(c0) || !std::isxdigit(c1)) {
                std::cerr << "  Invalid --uart-rx hex byte: " << hex.substr(i, 2) << "\n";
                return false;
            }
            u8 byte = static_cast<u8>(std::strtoul(hex.substr(i, 2).c_str(), nullptr, 16));
            parsed.push_back(byte);
        }
        config.pending_uart_bytes.insert(config.pending_uart_bytes.end(), parsed.begin(), parsed.end());
        return true;
    }
    return false;
}

// Parse all stimulus flags from Args
static StimulusConfig parse_stimulus_config(const Args& args) {
    StimulusConfig config;
    for (const auto& [key, value] : args.options) {
        if ((key == "pin" || key == "adc" || key == "uart-rx") &&
            !parse_stimulus_flag(key, value, config)) {
            std::cerr << "  Skipping invalid stimulus option --" << key << "\n";
        }
    }
    // Sort by at_cycle for efficient timed dispatch
    std::sort(config.timed_stimuli.begin(), config.timed_stimuli.end(),
        [](const TimedStimulus& a, const TimedStimulus& b) {
            return a.at_cycle < b.at_cycle;
        });
    return config;
}

// Apply all stimuli that are due at or before the given cycle
// Returns index of next stimulus to apply
static size_t apply_due_stimuli(Machine& machine, StimulusConfig& config,
                                 u64 current_cycle, size_t next_idx) {
    while (next_idx < config.timed_stimuli.size() &&
           config.timed_stimuli[next_idx].at_cycle <= current_cycle) {
        config.timed_stimuli[next_idx].apply(machine);
        next_idx++;
    }
    // Retry UART RX injection on every call — buffer stays until UART is ready
    if (config.uart_progress < config.pending_uart_bytes.size()) {
        auto uarts = machine.peripherals_of_type<Uart>();
        auto uarts8x = machine.peripherals_of_type<Uart8x>();
        while (config.uart_progress < config.pending_uart_bytes.size()) {
            u8 byte = config.pending_uart_bytes[config.uart_progress];
            bool ok = false;
            for (auto* u : uarts) {
                if (u->inject_received_byte(byte)) { ok = true; break; }
            }
            if (!ok) {
                for (auto* u : uarts8x) {
                    u->inject_received_byte(byte);
                    ok = true;
                    break;
                }
            }
            if (ok) {
                config.uart_progress++;
            } else {
                break; // UART not ready yet, retry next call
            }
        }
    }
    return next_idx;
}
