#include "doctest.h"

#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/gdb_stub.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/tracing.hpp"
#include "vioavr/core/viospice.hpp"
#include "vioavr/core/viospice_c.h"

#ifdef VIOAVR_HAVE_JIT
#include "vioavr/core/avr_jit.hpp"
#endif

#include "../../apps/vioavr/args.hpp"
#include "../../apps/vioavr/stimulus.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace vioavr::core;

namespace {

class RecordingTraceHook final : public ITraceHook {
public:
    bool active = true;
    std::vector<std::pair<u16, u8>> reads;
    std::vector<std::pair<u16, u8>> writes;

    [[nodiscard]] bool is_active() const noexcept override { return active; }

    void on_instruction(u32, u16, std::string_view) override {}
    void on_register_write(u8, u8) override {}
    void on_sreg_write(u8) override {}
    void on_memory_read(u16 addr, u8 val) override { reads.emplace_back(addr, val); }
    void on_memory_write(u16 addr, u8 val) override { writes.emplace_back(addr, val); }
    void on_interrupt(u8) override {}
};

#ifndef _WIN32
std::string gdb_send_recv(int fd, const std::string& payload) {
    uint8_t csum = 0;
    for (char c : payload) csum = static_cast<uint8_t>(csum + static_cast<uint8_t>(c));
    char tail[4];
    std::snprintf(tail, sizeof(tail), "#%02x", csum);
    std::string pkt = "$" + payload + tail;
    (void)::send(fd, pkt.data(), pkt.size(), 0);

    std::string buf;
    char ch = 0;
    while (::recv(fd, &ch, 1, 0) == 1) {
        if (ch == '$') {
            buf.clear();
            while (::recv(fd, &ch, 1, 0) == 1 && ch != '#') {
                buf.push_back(ch);
            }
            char c1 = 0, c2 = 0;
            (void)::recv(fd, &c1, 1, 0);
            (void)::recv(fd, &c2, 1, 0);
            char ack = '+';
            (void)::send(fd, &ack, 1, 0);
            return buf;
        }
    }
    return {};
}

int connect_tcp(uint16_t port) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (int i = 0; i < 40; ++i) {
        if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0) {
            return fd;
        }
        ::usleep(10000);
    }
    ::close(fd);
    return -1;
}
#endif

} // namespace

TEST_CASE("Wave K: Machine wires bus trace hook and SRAM/GPR watchpoints fire") {
    auto machine = Machine::create_for_device("ATmega328P");
    REQUIRE(machine != nullptr);

    RecordingTraceHook hook;
    machine->add_trace_hook(&hook);

    auto& cpu = machine->cpu();
    auto& bus = machine->bus();
    cpu.enable_jit(false);

    // ATmega328P SRAM starts at 0x0100. Use STD Y+0, r16 and LDD r17, Y+0.
    // Y (r29:r28) = 0x0100, r16 = 0x5A
    std::vector<u16> prog = {
        0xE0C0, // LDI r28, 0x00
        0xE0D1, // LDI r29, 0x01
        0xE50A, // LDI r16, 0x5A
        0x8308, // STD Y+0, r16
        0x8118, // LDD r17, Y+0
        0xCFFF, // RJMP -1
    };
    bus.load_flash(prog);
    machine->reset();
    for (int i = 0; i < 6; ++i) {
        cpu.step();
    }

    bool saw_write = false;
    for (auto [addr, val] : hook.writes) {
        if (addr == 0x0100 && val == 0x5A) saw_write = true;
    }
    bool saw_read = false;
    for (auto [addr, val] : hook.reads) {
        if (addr == 0x0100 && val == 0x5A) saw_read = true;
    }
    CHECK(saw_write);
    CHECK(saw_read);

    machine->remove_trace_hook(&hook);
}

TEST_CASE("Wave K: VioSpice C API validates external voltage pointers") {
    VioSpiceHandle h = vioavr_create("ATmega328P");
    REQUIRE(h != nullptr);

    CHECK(vioavr_set_external_voltages(h, 0, nullptr, nullptr) == VIOAVR_OK);
    CHECK(vioavr_set_external_voltages(h, 1, nullptr, nullptr) == VIOAVR_ERR_INVALID_PARAM);
    uint32_t id = 1;
    CHECK(vioavr_set_external_voltages(h, 1, &id, nullptr) == VIOAVR_ERR_INVALID_PARAM);
    double v = 3.3;
    CHECK(vioavr_set_external_voltages(h, 1, nullptr, &v) == VIOAVR_ERR_INVALID_PARAM);

    vioavr_destroy(h);
}

TEST_CASE("Wave K: VioSpice C API UART helpers support AVR8X uart8x0_") {
    VioSpiceHandle h = vioavr_create("ATmega4809");
    REQUIRE(h != nullptr);

    CHECK(vioavr_uart_can_inject_rx(h));
    CHECK(vioavr_uart_inject_rx(h, 0x42) == VIOAVR_OK);
    CHECK_FALSE(vioavr_uart_has_tx_byte(h));
    CHECK(vioavr_uart_read_tx_byte(h) == 0);

    // Transmit a real byte via ATmega4809 USART0 (CTRLB=0x0806 TXEN=0x40, TXDATAL=0x0802)
    std::vector<u16> prog = {
        0xE400, // LDI r16, 0x40 (TXEN)
        0x9300, 0x0806, // STS USART0.CTRLB, r16
        0xE50A, // LDI r16, 0x5A
        0x9300, 0x0802, // STS USART0.TXDATAL, r16
        0xCFFF, // RJMP -1
    };
    auto* spice = reinterpret_cast<vioavr::core::VioSpice*>(h);
    spice->bus().load_flash(prog);
    spice->reset();
    spice->step_duration(0.005); // 5 ms at 3.33 MHz (> 1 frame at default baud)
    CHECK(vioavr_uart_has_tx_byte(h));
    CHECK(vioavr_uart_read_tx_byte(h) == 0x5A);

    vioavr_destroy(h);
}

TEST_CASE("Wave K: Args numeric/cycle parsing and stimulus 2-letter port normalization") {
    Args args;
    args.options["good"] = "1234";
    args.options["bad"] = "12abc";
    args.options["empty"] = "";
    CHECK(args.get_as<int>("good", -1) == 1234);
    CHECK(args.get_as<int>("bad", -1) == -1);
    CHECK(args.get_as<int>("empty", -1) == -1);

    CHECK(Args::parse_cycles("100") == 100ULL);
    CHECK(Args::parse_cycles("5k") == 5000ULL);
    CHECK(Args::parse_cycles("2M") == 2'000'000ULL);
    CHECK(Args::parse_cycles("10xyz") == 0ULL);
    CHECK(Args::parse_cycles("-5") == 0ULL);

    auto p1 = parse_pin_spec("PA.3");
    REQUIRE(p1.has_value());
    CHECK(p1->first == "PORTA");
    CHECK(p1->second == 3);

    auto p2 = parse_pin_spec("PZ.7");
    REQUIRE(p2.has_value());
    CHECK(p2->first == "PORTZ");
    CHECK(p2->second == 7);
}

#ifdef VIOAVR_HAVE_JIT
TEST_CASE("Wave K: AvrJit refuses skip instructions at end of flash") {
    jit::AvrJit jit_engine;
    // Single-word flash ending in SBIS/SBIC/SBRC/SBRS — pc + 1 >= flash_size_ (1).
    u16 opcodes[] = {
        0x9B00, // SBIS 0, 0
        0x9900, // SBIC 0, 0
        0xFC00, // SBRC r0, 0
        0xFE00, // SBRS r0, 0
    };
    for (u16 op : opcodes) {
        jit_engine.invalidate_all();
        CHECK_FALSE(jit_engine.translate(0, &op, 1, 0x5F, 0x20, 0x57));
    }
}
#endif

#ifndef _WIN32
TEST_CASE("Wave K: GDB memory map reports actual sram_bytes/mapped_eeprom and rejects out-of-range watchpoints") {
    auto machine = Machine::create_for_device("ATmega4809");
    REQUIRE(machine != nullptr);

    machine->enable_gdb(0);
    uint16_t port = 0;
    for (int i = 0; i < 100 && port == 0; ++i) {
        port = machine->gdb_port();
        if (port == 0) ::usleep(5000);
    }
    REQUIRE(port > 0);

    int fd = connect_tcp(port);
    REQUIRE(fd >= 0);

    const std::string mmap = gdb_send_recv(fd, "qXfer:memory-map:read::0,1000");
    CHECK(mmap.find("length=\"0x1800\"") != std::string::npos); // 6144 bytes SRAM on ATmega4809
    CHECK(mmap.find("start=\"0x801400\" length=\"0x100\"") != std::string::npos); // mapped_eeprom

    // Out-of-range watchpoint (> 0xFFFF after subtracting 0x800000) must return E01.
    CHECK(gdb_send_recv(fd, "Z2,810000,1") == "E01");
    CHECK(gdb_send_recv(fd, "z2,810000,1") == "E01");
    // Valid watchpoint succeeds.
    CHECK(gdb_send_recv(fd, "Z2,802800,1") == "OK");

    ::close(fd);
    machine->disable_gdb();
}
#endif
