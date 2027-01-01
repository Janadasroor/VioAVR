#include "vioavr/core/bridge_shm_server.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/gdb_stub.hpp"
#include "vioavr/core/machine.hpp"
#include <atomic>
#include <cctype>
#include <csignal>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace vioavr::core;

namespace {

std::atomic<BridgeShmServer*> global_server{nullptr};
volatile sig_atomic_t g_stop_requested = 0;

bool parse_strict_uint(const std::string& s, uint64_t& out) {
    if (s.empty()) return false;
    uint64_t val = 0;
    for (unsigned char c : s) {
        if (!std::isdigit(c)) return false;
        const uint64_t digit = static_cast<uint64_t>(c - '0');
        if (val > (std::numeric_limits<uint64_t>::max() - digit) / 10ULL) return false;
        val = val * 10ULL + digit;
    }
    out = val;
    return true;
}

} // namespace

void signal_handler(int /*signal*/) {
    g_stop_requested = 1;
    if (auto* srv = global_server.load(std::memory_order_acquire)) {
        srv->stop();
    }
}

void print_help(const char* prog) {
    std::cout << "Usage: " << prog << " [options]\n"
              << "Options:\n"
              << "  --mcu <name>      Select MCU (default: atmega328p)\n"
              << "  --instance <id>   SHM instance name (default: MCU name)\n"
              << "                    Must match the mcu_type/instance param in the netlist's\n"
              << "                    .model d_vioavr(...) line (the code model uses the\n"
              << "                    mcu_type value as the SHM instance name)\n"
              << "  --freq <hz>       CPU clock frequency in Hz (default: 16000000)\n"
              << "  --gdb <port>      Start GDB stub on port (1..65535)\n"
              << "  --help            Show this help\n";
}

int main(int argc, char** argv) {
    std::string mcu_name = "atmega328p";
    std::string instance_name;  // Default to mcu_name if not set
    bool instance_explicit = false;
    int gdb_port = -1;
    uint32_t frequency = 16000000;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--mcu") {
            if (i + 1 >= argc) {
                std::cerr << "Error: --mcu requires a value.\n";
                return 1;
            }
            mcu_name = argv[++i];
        } else if (arg == "--instance") {
            if (i + 1 >= argc) {
                std::cerr << "Error: --instance requires a value.\n";
                return 1;
            }
            instance_name = argv[++i];
            instance_explicit = true;
        } else if (arg == "--gdb") {
            if (i + 1 >= argc) {
                std::cerr << "Error: --gdb requires a port number.\n";
                return 1;
            }
            uint64_t parsed = 0;
            if (!parse_strict_uint(argv[++i], parsed) || parsed < 1 || parsed > 65535) {
                std::cerr << "Error: invalid --gdb port (expected 1..65535).\n";
                return 1;
            }
            gdb_port = static_cast<int>(parsed);
        } else if (arg == "--freq") {
            if (i + 1 >= argc) {
                std::cerr << "Error: --freq requires a frequency in Hz.\n";
                return 1;
            }
            uint64_t parsed = 0;
            if (!parse_strict_uint(argv[++i], parsed) || parsed == 0 ||
                parsed > std::numeric_limits<uint32_t>::max()) {
                std::cerr << "Error: invalid --freq value (expected 1.."
                          << std::numeric_limits<uint32_t>::max() << ").\n";
                return 1;
            }
            frequency = static_cast<uint32_t>(parsed);
        } else if (arg == "--help") {
            print_help(argv[0]);
            return 0;
        } else {
            std::cerr << "Error: unknown option '" << arg << "'. Use --help for usage.\n";
            return 1;
        }
    }
    if (!instance_explicit) instance_name = mcu_name;
    if (instance_name.empty() || instance_name.find('/') != std::string::npos) {
        std::cerr << "Error: invalid --instance name '" << instance_name << "'.\n";
        return 1;
    }

    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    try {
        std::cout << "--- VioAVR Shared Memory Bridge Daemon ---" << std::endl;

        auto const_device = DeviceCatalog::find(mcu_name);
        if (!const_device) {
            std::cerr << "Error: MCU '" << mcu_name << "' not found in catalog." << std::endl;
            return 1;
        }

        DeviceDescriptor device = *const_device;
        device.cpu_frequency_hz = frequency;

        std::cout << "MCU:      " << mcu_name << std::endl;
        std::cout << "Instance: " << instance_name << std::endl;
        std::cout << "Clock:    " << frequency << " Hz" << std::endl;

        BridgeShmServer server(device, instance_name);
        global_server.store(&server, std::memory_order_release);
        struct ServerGuard {
            ~ServerGuard() { global_server.store(nullptr, std::memory_order_release); }
        } guard;

        // Start GDB Stub if requested
        if (gdb_port > 0) {
            std::cout << "GDB Stub:  Internal (port " << gdb_port << ")" << std::endl;
            server.start_gdb(static_cast<uint16_t>(gdb_port));
        }

        if (!g_stop_requested) {
            server.run_loop();
        }
    } catch (const std::exception& e) {
        std::cerr << "Fatal Error: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
