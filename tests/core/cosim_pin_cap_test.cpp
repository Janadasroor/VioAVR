// Regression test for dynamic per-chip pin mapping in d_cosim (avr_cosim_shim.cpp):
//  - ATmega328P N=1 -> 32 pins, N=2 -> 64 pins (backward compatible)
//  - ATxmega128A1U N=1 -> 88 pins (11 ports: PORTA..PORTR)
//  - ATxmega128A1U GPIO outputs on PORTF pin 0 (global 40) and PORTK pin 3 (global 67)
//  - ATxmega128A1U external input injection on pins >= 32 and OOB safety
//  - Optional `pins=<N>` override

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
#include "ngspice/cmtypes.h"
#include "ngspice/cosim.h"
}

namespace {

using CosimSetupFn = void (*)(struct co_info*);

struct CaptureState {
    std::unordered_map<unsigned int, Digital_t> last_out;
    unsigned int oob_count = 0;
    unsigned int max_pin_limit = 0;
};

CaptureState* g_capture = nullptr;

void test_out_fn(struct co_info* /*info*/, unsigned int bit, Digital_t* value) {
    if (!g_capture || !value) return;
    if (bit >= g_capture->max_pin_limit) {
        g_capture->oob_count++;
        return;
    }
    g_capture->last_out[bit] = *value;
}

std::string make_ihex_record(uint16_t addr, const std::vector<uint8_t>& bytes) {
    uint8_t sum = static_cast<uint8_t>(bytes.size()) +
                  static_cast<uint8_t>((addr >> 8) & 0xFFU) +
                  static_cast<uint8_t>(addr & 0xFFU);
    std::ostringstream oss;
    oss << ':' << std::uppercase << std::hex << std::setfill('0')
        << std::setw(2) << bytes.size()
        << std::setw(4) << addr
        << "00";
    for (uint8_t b : bytes) {
        oss << std::setw(2) << static_cast<unsigned>(b);
        sum = static_cast<uint8_t>(sum + b);
    }
    uint8_t checksum = static_cast<uint8_t>((~sum + 1U) & 0xFFU);
    oss << std::setw(2) << static_cast<unsigned>(checksum) << '\n';
    return oss.str();
}

void write_word_le(std::vector<uint8_t>& buf, uint16_t w) {
    buf.push_back(static_cast<uint8_t>(w & 0xFFU));
    buf.push_back(static_cast<uint8_t>((w >> 8) & 0xFFU));
}

// LDI r16, imm8 => 0xE000 | ((imm8 & 0xF0) << 4) | (imm8 & 0x0F)
uint16_t enc_ldi_r16(uint8_t imm) {
    return static_cast<uint16_t>(0xE000U | ((imm & 0xF0U) << 4U) | (imm & 0x0FU));
}

// STS k, r16 => word1: 0x9300, word2: k
void emit_sts_r16(std::vector<uint8_t>& buf, uint16_t addr) {
    write_word_le(buf, 0x9300U);
    write_word_le(buf, addr);
}

std::string write_temp_hex(const char* name, const std::vector<uint8_t>& code) {
    std::string path = std::string("/tmp/vioavr_cosim_test_") + name + ".hex";
    std::ofstream ofs(path);
    ofs << make_ihex_record(0x0000U, code);
    ofs << ":00000001FF\n";
    return path;
}

bool check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        return false;
    }
    return true;
}

}  // namespace

int main() {
    const char* lib_path = std::getenv("VIOAVR_COSIM_LIB");
    if (!lib_path || !*lib_path) {
        std::fprintf(stderr, "SKIP: VIOAVR_COSIM_LIB not set\n");
        return 77;
    }

    void* handle = dlopen(lib_path, RTLD_NOW | RTLD_GLOBAL);
    if (!handle) {
        std::fprintf(stderr, "FAIL: dlopen(%s): %s\n", lib_path, dlerror());
        return 1;
    }

    auto setup_fn = reinterpret_cast<CosimSetupFn>(dlsym(handle, "Cosim_setup"));
    if (!check(setup_fn != nullptr, "Cosim_setup symbol found")) {
        dlclose(handle);
        return 1;
    }

    // Minimal loop firmware: RJMP -1 (0xCFFF)
    std::vector<uint8_t> nop_loop;
    write_word_le(nop_loop, 0xCFFFU);
    const std::string nop_hex = write_temp_hex("nop", nop_loop);

    // ATxmega128A1U firmware:
    //   PORTF_DIRSET (0x06A1) = 0x01  (pin 0 output)
    //   PORTF_OUTSET (0x06A5) = 0x01  (pin 0 HIGH -> global pin 40)
    //   PORTK_DIRSET (0x0721) = 0x08  (pin 3 output)
    //   PORTK_OUTSET (0x0725) = 0x08  (pin 3 HIGH -> global pin 67)
    //   RJMP -1
    std::vector<uint8_t> xmega_code;
    write_word_le(xmega_code, enc_ldi_r16(0x01U));
    emit_sts_r16(xmega_code, 0x06A1U);  // PORTF_DIRSET
    emit_sts_r16(xmega_code, 0x06A5U);  // PORTF_OUTSET
    write_word_le(xmega_code, enc_ldi_r16(0x08U));
    emit_sts_r16(xmega_code, 0x0721U);  // PORTK_DIRSET
    emit_sts_r16(xmega_code, 0x0725U);  // PORTK_OUTSET
    write_word_le(xmega_code, 0xCFFFU); // RJMP .
    const std::string xmega_hex = write_temp_hex("xmega_gpio", xmega_code);

    bool ok = true;

    // 1. ATmega328P N=1 -> 32 pins
    {
        char* argv[] = {
            const_cast<char*>("atmega328p"),
            const_cast<char*>(nop_hex.c_str())
        };
        struct co_info info {
            .sim_argc = 2,
            .sim_argv = argv,
        };
        info.out_fn = test_out_fn;
        setup_fn(&info);
        ok &= check(info.handle != nullptr, "ATmega328P N=1 setup");
        ok &= check(info.in_count == 32 && info.out_count == 32, "ATmega328P N=1 exposes 32 pins");
        if (info.cleanup) info.cleanup(&info);
    }

    // 2. ATmega328P N=2 -> 64 pins
    {
        char* argv[] = {
            const_cast<char*>("atmega328p"),
            const_cast<char*>(nop_hex.c_str()),
            const_cast<char*>("atmega328p"),
            const_cast<char*>(nop_hex.c_str())
        };
        struct co_info info {
            .sim_argc = 4,
            .sim_argv = argv,
        };
        info.out_fn = test_out_fn;
        setup_fn(&info);
        ok &= check(info.handle != nullptr, "ATmega328P N=2 setup");
        ok &= check(info.in_count == 64 && info.out_count == 64, "ATmega328P N=2 exposes 64 pins");
        if (info.cleanup) info.cleanup(&info);
    }

    // 3. ATxmega128A1U N=1 -> 88 pins + GPIO output on PORTF.0 (40) and PORTK.3 (67)
    {
        char* argv[] = {
            const_cast<char*>("atxmega128a1u"),
            const_cast<char*>(xmega_hex.c_str()),
            const_cast<char*>("0"),
            const_cast<char*>("step=1e-6")
        };
        CaptureState cap;
        cap.max_pin_limit = 88;
        g_capture = &cap;

        struct co_info info {
            .sim_argc = 4,
            .sim_argv = argv,
        };
        info.out_fn = test_out_fn;
        info.vtime = 0.0;
        setup_fn(&info);
        ok &= check(info.handle != nullptr, "ATxmega128A1U N=1 setup");
        ok &= check(info.in_count == 88 && info.out_count == 88, "ATxmega128A1U exposes 88 pins");

        if (info.handle && info.step) {
            info.vtime = 5.0e-6;
            info.step(&info);

            // External input on pins >= 32 (PORTF.1 = 41, PORTK.4 = 68) and OOB pin 88
            Digital_t hi {ONE, STRONG};
            info.in_fn(&info, 41U, &hi);
            info.in_fn(&info, 68U, &hi);
            info.in_fn(&info, 88U, &hi);  // Must be ignored safely
            info.vtime = 6.0e-6;
            info.step(&info);
        }

        ok &= check(cap.oob_count == 0, "ATxmega128A1U emitted no OOB pin IDs");
        auto it_f0 = cap.last_out.find(40U);
        auto it_k3 = cap.last_out.find(67U);
        ok &= check(it_f0 != cap.last_out.end() &&
                    it_f0->second.state == ONE &&
                    it_f0->second.strength == STRONG,
                    "ATxmega128A1U PORTF.0 drove global pin 40 HIGH/STRONG");
        ok &= check(it_k3 != cap.last_out.end() &&
                    it_k3->second.state == ONE &&
                    it_k3->second.strength == STRONG,
                    "ATxmega128A1U PORTK.3 drove global pin 67 HIGH/STRONG");

        if (info.cleanup) info.cleanup(&info);
        g_capture = nullptr;
    }

    // 4. Optional pins=96 override
    {
        char* argv[] = {
            const_cast<char*>("atxmega128a1u"),
            const_cast<char*>(nop_hex.c_str()),
            const_cast<char*>("pins=96")
        };
        struct co_info info {
            .sim_argc = 3,
            .sim_argv = argv,
        };
        info.out_fn = test_out_fn;
        setup_fn(&info);
        ok &= check(info.handle != nullptr, "ATxmega128A1U pins=96 setup");
        ok &= check(info.in_count == 96 && info.out_count == 96, "pins=96 override exposes 96 pins");
        if (info.cleanup) info.cleanup(&info);
    }

    std::remove(nop_hex.c_str());
    std::remove(xmega_hex.c_str());
    dlclose(handle);

    if (ok) {
        std::printf("PASS: all d_cosim pin cap & ATxmega checks passed\n");
        return 0;
    }
    return 1;
}
