#include "doctest.h"

#include "vioavr/core/machine.hpp"
#include "vioavr/core/vcd_writer.hpp"

#include "../../apps/vioavr/stimulus.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {

std::string read_file_all(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

#ifndef _WIN32
void send_rsp_packet(int fd, const std::string& payload) {
    uint8_t sum = 0;
    for (char c : payload) sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(c));
    char hex_sum[4];
    std::snprintf(hex_sum, sizeof(hex_sum), "%02x", sum);
    std::string pkt = "$" + payload + "#" + hex_sum;
    size_t sent = 0;
    while (sent < pkt.size()) {
        ssize_t n = ::write(fd, pkt.data() + sent, pkt.size() - sent);
        if (n <= 0) break;
        sent += static_cast<size_t>(n);
    }
}

std::string recv_rsp_packet(int fd) {
    char ch = 0;
    while (::read(fd, &ch, 1) == 1) {
        if (ch == '$') break;
    }
    std::string body;
    while (::read(fd, &ch, 1) == 1 && ch != '#') {
        body.push_back(ch);
    }
    char sum[2] = {0, 0};
    if (::read(fd, sum, 2) != 2) return {};
    const char ack = '+';
    (void)::write(fd, &ack, 1);
    return body;
}
#endif

} // namespace

TEST_CASE("Wave G: VcdWriter validates width/tokens, masks 1-bit values, and handles initial all-ones") {
    const auto tmp = std::filesystem::temp_directory_path() / "vioavr_wave_g_test.vcd";
    std::filesystem::remove(tmp);

    {
        vioavr::core::VcdWriter vcd(tmp.string());
        vcd.add_signal("bad_zero", 0, "z");
        vcd.add_signal("bad_neg", -4, "n");
        vcd.add_signal("bad_wide", 65, "w");
        vcd.add_signal("bad name", 1, "s");
        vcd.add_signal("", 1, "e");
        vcd.add_signal("ok_name", 1, "bad id");

        vcd.add_signal("bit0", 1, "a");
        vcd.add_signal("word64", 64, "b");
        vcd.write_header();

        vcd.next_timestamp(10);
        vcd.update_signal("a", 3); // masks to 1
        vcd.update_signal("b", 0xFFFFFFFFFFFFFFFFULL); // must NOT be dropped
        vcd.next_timestamp(5); // non-monotonic, must be ignored
        vcd.next_timestamp(20);
        vcd.update_signal("a", 2); // masks to 0
    }

    const std::string content = read_file_all(tmp);
    std::filesystem::remove(tmp);

    CHECK(content.find("bad_zero") == std::string::npos);
    CHECK(content.find("bad_neg") == std::string::npos);
    CHECK(content.find("bad_wide") == std::string::npos);
    CHECK(content.find("bad name") == std::string::npos);
    CHECK(content.find("ok_name") == std::string::npos);

    CHECK(content.find("$var wire 1 a bit0 $end") != std::string::npos);
    CHECK(content.find("$var wire 64 b word64 $end") != std::string::npos);
    CHECK(content.find("#10\n1a\n") != std::string::npos);
    CHECK(content.find("b" + std::string(64, '1') + " b\n") != std::string::npos);
    CHECK(content.find("#5\n") == std::string::npos);
    CHECK(content.find("#20\n0a\n") != std::string::npos);
    CHECK(content.find("$dumpoff\n$end\n") != std::string::npos);
}

TEST_CASE("Wave G: VcdWriter safely ignores writes when file cannot be opened") {
    vioavr::core::VcdWriter vcd("/nonexistent_dir_wave_g/should_not_open.vcd");
    vcd.add_signal("sig", 8, "s");
    vcd.write_header();
    vcd.next_timestamp(10);
    vcd.update_signal("sig", 0x42);
    CHECK(true);
}

TEST_CASE("Wave G: stimulus.hpp strictly rejects malformed pin, cycle, ADC, and UART hex inputs") {
    StimulusConfig cfg;

    // Invalid pin specs
    CHECK_FALSE(parse_pin_spec("PORTB.").has_value());
    CHECK_FALSE(parse_pin_spec("PORTB. 3").has_value());
    CHECK_FALSE(parse_pin_spec("PORTB.8").has_value());
    CHECK_FALSE(parse_pin_spec(".3").has_value());
    CHECK(parse_pin_spec("PORTB.3").has_value());

    // Invalid --pin values and cycles
    CHECK_FALSE(parse_stimulus_flag("pin", "PORTB.3=abc", cfg));
    CHECK_FALSE(parse_stimulus_flag("pin", "PORTB.3=1x", cfg));
    CHECK_FALSE(parse_stimulus_flag("pin", "PORTB.3=", cfg));
    CHECK_FALSE(parse_stimulus_flag("pin", "PORTB.3=1@-5", cfg));
    CHECK_FALSE(parse_stimulus_flag("pin", "PORTB.3=1@abc", cfg));
    CHECK(parse_stimulus_flag("pin", "PORTB.3=1@10k", cfg));

    // Invalid --adc channel and non-finite voltages
    CHECK_FALSE(parse_stimulus_flag("adc", "abc=2.5", cfg));
    CHECK_FALSE(parse_stimulus_flag("adc", "=2.5", cfg));
    CHECK_FALSE(parse_stimulus_flag("adc", "128=2.5", cfg));
    CHECK_FALSE(parse_stimulus_flag("adc", "0=nan", cfg));
    CHECK_FALSE(parse_stimulus_flag("adc", "0=inf", cfg));
    CHECK_FALSE(parse_stimulus_flag("adc", "0=abc", cfg));
    CHECK_FALSE(parse_stimulus_flag("adc", "0=", cfg));
    CHECK(parse_stimulus_flag("adc", "0=2.5@500", cfg));

    // Invalid --uart-rx hex
    CHECK_FALSE(parse_stimulus_flag("uart-rx", "ZZ", cfg));
    CHECK_FALSE(parse_stimulus_flag("uart-rx", "1G", cfg));
    CHECK_FALSE(parse_stimulus_flag("uart-rx", "abc", cfg));
    CHECK(cfg.pending_uart_bytes.empty());

    CHECK(parse_stimulus_flag("uart-rx", "48 69", cfg));
    REQUIRE(cfg.pending_uart_bytes.size() == 2);
    CHECK(cfg.pending_uart_bytes[0] == 0x48);
    CHECK(cfg.pending_uart_bytes[1] == 0x69);
}

#ifndef _WIN32
TEST_CASE("Wave G: GdbStub strictly rejects malformed RSP commands and avoids memory-read wraparound") {
    auto machine = vioavr::core::Machine::create_for_device("ATmega328P");
    REQUIRE(machine != nullptr);

    std::vector<vioavr::core::u16> program = {0x9408, 0x0000};
    machine->bus().load_flash(program);
    machine->enable_gdb(0);
    machine->reset();
    machine->cpu().halt();

    uint16_t port = 0;
    for (int i = 0; i < 200; ++i) {
        port = machine->gdb_port();
        if (port != 0) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(port != 0);

    int sock = ::socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(sock >= 0);
    struct timeval tv {};
    tv.tv_sec = 5;
    ::setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(::connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);

    // Valid write/read round-trip on R16
    send_rsp_packet(sock, "P10=aa");
    CHECK(recv_rsp_packet(sock) == "OK");
    send_rsp_packet(sock, "p10");
    CHECK(recv_rsp_packet(sock) == "aa");

    // Malformed register commands
    send_rsp_packet(sock, "p1z");
    CHECK(recv_rsp_packet(sock) == "E01");
    send_rsp_packet(sock, "p-1");
    CHECK(recv_rsp_packet(sock) == "E01");
    send_rsp_packet(sock, "P10=1z");
    CHECK(recv_rsp_packet(sock) == "E01");
    send_rsp_packet(sock, "P10=");
    CHECK(recv_rsp_packet(sock) == "E01");

    // Malformed memory commands
    send_rsp_packet(sock, "m100xyz,4");
    CHECK(recv_rsp_packet(sock) == "E01");
    send_rsp_packet(sock, "M800100,1:ab00");
    CHECK(recv_rsp_packet(sock) == "E01");
    send_rsp_packet(sock, "M800100,1:zz");
    CHECK(recv_rsp_packet(sock) == "E01");

    // Overflowing memory read must NOT wrap around into flash word 0 (0x08, 0x94)
    send_rsp_packet(sock, "mffffffffffffffff,4");
    CHECK(recv_rsp_packet(sock) == "00000000");

    // Malformed breakpoint commands
    send_rsp_packet(sock, "Z0xyz,4,2");
    CHECK(recv_rsp_packet(sock) == "E01");
    send_rsp_packet(sock, "Z0,,2");
    CHECK(recv_rsp_packet(sock) == "E01");
    send_rsp_packet(sock, "Z0,4,");
    CHECK(recv_rsp_packet(sock) == "E01");
    send_rsp_packet(sock, "Z0,4,2");
    CHECK(recv_rsp_packet(sock) == "OK");
    send_rsp_packet(sock, "z0,4,2");
    CHECK(recv_rsp_packet(sock) == "OK");

    ::close(sock);
    machine->disable_gdb();
}
#endif
