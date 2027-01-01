#include "doctest.h"
#include "vioavr/core/ac8x.hpp"
#include "vioavr/core/adc10b.hpp"
#include "vioavr/core/adcea.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/opamp.hpp"
#include "vioavr/core/vcd_writer.hpp"
#include "vioavr/core/xmegaac.hpp"
#include "vioavr/core/zcd.hpp"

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

using namespace vioavr::core;

std::string read_file_text(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

#ifndef _WIN32
void send_rsp(int fd, const std::string& payload) {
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

std::string recv_rsp(int fd) {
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

TEST_CASE("Wave I: Adc10b preserves SAMPNUM[3] and LEFTADJ in CTRLF") {
    Adc10bDescriptor d{};
    d.ctrla_address = 0x0600;
    d.ctrlb_address = 0x0601;
    d.ctrlc_address = 0x0602;
    d.ctrld_address = 0x0603;
    d.ctrle_address = 0x0604;
    d.ctrlf_address = 0x0605;
    d.intctrl_address = 0x0606;
    d.intflags_address = 0x0607;
    d.status_address = 0x0608;
    d.command_address = 0x060A;
    d.muxpos_address = 0x060B;
    d.result_address = 0x0610;

    AnalogSignalBank bank;
    bank.set_voltage(0, 2.5);

    Adc10b adc(d);
    adc.reset();
    adc.set_analog_signal_bank(&bank);

    // Verify SAMPNUM[3] (bit 3) and LEFTADJ (bit 4) are preserved on CTRLF write
    adc.write(d.ctrlf_address, 0xFF);
    CHECK(adc.read(d.ctrlf_address) == 0x5F);

    // LEFTADJ=1 with 10-bit single sample shifts result left by 6
    adc.write(d.ctrla_address, 0x01);
    adc.write(d.ctrlf_address, 0x10); // LEFTADJ=1, SAMPNUM=0
    adc.write(d.muxpos_address, 0x00);
    adc.write(d.command_address, 0x11); // 10-bit, START
    adc.tick(10000);
    const u16 res = static_cast<u16>(adc.read(d.result_address)) |
                    static_cast<u16>(adc.read(d.result_address + 1) << 8);
    CHECK((res & 0x003FU) == 0U);
    CHECK((res >> 6U) == doctest::Approx(512).epsilon(1));
}

TEST_CASE("Wave I: AdcEa LEFTADJ shift accounts for SAMPNUM accumulation") {
    AdcEaDescriptor d{};
    d.ctrla_address = 0x0600;
    d.ctrlb_address = 0x0601;
    d.ctrlc_address = 0x0602;
    d.ctrld_address = 0x0603;
    d.intctrl_address = 0x0604;
    d.intflags_address = 0x0605;
    d.status_address = 0x0606;
    d.ctrle_address = 0x0608;
    d.ctrlf_address = 0x0609;
    d.command_address = 0x060A;
    d.muxpos_address = 0x060C;
    d.result_address = 0x0610;

    AnalogSignalBank bank;
    bank.set_voltage(0, 2.5); // half of 5.0V -> ~2048 in 12-bit

    AdcEa adc(d);
    adc.reset();
    adc.set_analog_signal_bank(&bank);
    adc.write(d.ctrla_address, 0x01);
    adc.write(d.ctrlf_address, 0x14); // LEFTADJ=1, SAMPNUM=4 (16 samples -> 16-bit full width)
    adc.write(d.muxpos_address, 0x00);
    adc.write(d.command_address, 0x21); // 12-bit, START
    adc.tick(10000);
    const u32 res = static_cast<u32>(adc.read(d.result_address)) |
                    (static_cast<u32>(adc.read(d.result_address + 1)) << 8) |
                    (static_cast<u32>(adc.read(d.result_address + 2)) << 16) |
                    (static_cast<u32>(adc.read(d.result_address + 3)) << 24);
    // 16 * 2048 = 32768 (not shifted past 16 bits)
    CHECK(res == doctest::Approx(32768).epsilon(32));
}

TEST_CASE("Wave I: XmegaAc WINTMODE=ABOVE triggers when wstate >= 2") {
    XmegaAcDescriptor d{};
    d.ac0ctrl_address = 0x0380;
    d.ac1ctrl_address = 0x0381;
    d.ac0mux_address = 0x0382;
    d.ac1mux_address = 0x0383;
    d.ctrla_address = 0x0384;
    d.ctrlb_address = 0x0385;
    d.winctrl_address = 0x0386;
    d.status_address = 0x0387;
    d.vector_index = 10;

    AnalogSignalBank bank;
    XmegaAc ac(d);
    ac.set_analog_signal_bank(&bank);
    ac.reset();

    // Enable AC, AC0, AC1; WINCTRL: WEN=1 (0x10), WINTMODE=ABOVE (0x04), WINTLVL=1 (0x01)
    ac.write(d.ctrla_address, 0x01);
    ac.write(d.ac0ctrl_address, 0x01);
    ac.write(d.ac1ctrl_address, 0x01);
    ac.write(d.ac0mux_address, 0x00); // pos=0, neg=8
    ac.write(d.ac1mux_address, 0x08); // pos=1, neg=8

    bank.set_voltage(8, 2.0);
    bank.set_voltage(0, 1.0); // AC0=0
    bank.set_voltage(1, 1.0); // AC1=0 -> wstate=0 (BELOW)
    ac.write(d.winctrl_address, 0x15);
    ac.tick(1);
    CHECK((ac.read(d.status_address) & 0x04U) == 0U);

    // Transition to wstate=2 (AC1=1, AC0=0 => ABOVE)
    bank.set_voltage(1, 3.0);
    ac.tick(1);
    CHECK((ac.read(d.status_address) & 0xC0U) == 0x00U); // ABOVE
    CHECK((ac.read(d.status_address) & 0x04U) != 0U);   // WIF must fire
}

TEST_CASE("Wave I: Opamp voltage-follower mode returns unity-gain vpos") {
    OpampDescriptor d{};
    d.ctrla_address = 0x0100;
    d.ctrlb_address = 0x0101;
    d.resctrl_address = 0x0102;
    d.muxctrl_address = 0x0103;

    AnalogSignalBank bank;
    bank.set_voltage(1, 2.5);

    Opamp op(d, 0);
    op.set_vdd(5.0);
    op.set_analog_signal_bank(&bank);
    op.reset();

    op.write(d.ctrla_address, 0x01);   // ENABLE
    op.write(d.resctrl_address, 0x00); // WIP0 -> gain = 16/15
    op.write(d.muxctrl_address, 0x71); // muxneg=0x07 (output feedback), muxpos=1
    op.tick(1);
    const double g = 16.0 / 15.0;
    CHECK(op.output_voltage() == doctest::Approx((g / (1.0 + g)) * 2.5).epsilon(0.001));
}

TEST_CASE("Wave I: ZCD preserves CTRLA.RUNSTDBY (bit 7)") {
    ZcdDescriptor d{};
    d.ctrla_address = 0x0100;
    d.intctrl_address = 0x0101;
    d.status_address = 0x0102;

    Zcd zcd(d, 0);
    zcd.reset();
    zcd.write(d.ctrla_address, 0x81); // RUNSTDBY | ENABLE
    CHECK(zcd.read(d.ctrla_address) == 0x81);
}

TEST_CASE("Wave I: EventSystem exposes sync channel and user levels") {
    EvsysDescriptor d{};
    d.channels_address = 0x0190;
    d.channel_count = 4;
    d.users_address = 0x01A0;
    d.user_count = 4;
    d.sync_channels_address = 0x0182;
    d.sync_channel_count = 4;
    d.sync_users_address = 0x01B0;
    d.sync_user_count = 4;

    EventSystem evsys(d);
    evsys.reset();
    evsys.write(0x0182, 0x0A); // sync ch0 -> gen 0x0A
    evsys.write(0x01B0, 0x01); // sync user0 -> sync ch0 (1-based)

    CHECK_FALSE(evsys.get_sync_channel_level(0));
    CHECK_FALSE(evsys.get_sync_user_level(0));

    evsys.trigger_event(0x0A, true);
    CHECK(evsys.get_sync_channel_level(0));
    CHECK(evsys.get_sync_user_level(0));

    evsys.trigger_event(0x0A, false);
    CHECK_FALSE(evsys.get_sync_channel_level(0));
    CHECK_FALSE(evsys.get_sync_user_level(0));
}

TEST_CASE("Wave I: VcdWriter logs IEEE-1364 real analog signals and supports explicit flush") {
    const auto tmp = std::filesystem::temp_directory_path() / "vioavr_wave_i_real.vcd";
    std::filesystem::remove(tmp);

    {
        VcdWriter vcd(tmp.string());
        vcd.add_real_signal("vout", "r0");
        vcd.write_header();
        vcd.next_timestamp(100);
        vcd.update_real_signal("r0", 3.3);
        vcd.next_timestamp(200);
        vcd.update_real_signal("r0", 3.3); // duplicate suppressed
        vcd.update_real_signal("r0", 1.25);
        vcd.flush();
    }

    const std::string content = read_file_text(tmp);
    std::filesystem::remove(tmp);

    CHECK(content.find("$var real 64 r0 vout $end") != std::string::npos);
    CHECK(content.find("#100\nr3.3 r0\n") != std::string::npos);
    CHECK(content.find("#200\nr1.25 r0\n") != std::string::npos);
}

#ifndef _WIN32
TEST_CASE("Wave I: GdbStub vCont?, qXfer:memory-map:read, vFlash*, and Z2/Z3/Z4 watchpoints") {
    auto machine = Machine::create_for_device("ATmega328P");
    REQUIRE(machine != nullptr);

    std::vector<u16> program = {0x9408, 0x0000};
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

    // vCont? advertises only supported actions
    send_rsp(sock, "vCont?");
    CHECK(recv_rsp(sock) == "vCont;c;s");

    // qSupported advertises qXfer:memory-map:read+
    send_rsp(sock, "qSupported");
    CHECK(recv_rsp(sock).find("qXfer:memory-map:read+") != std::string::npos);

    // qXfer:memory-map:read returns XML memory map
    send_rsp(sock, "qXfer:memory-map:read::0,400");
    const std::string mmap = recv_rsp(sock);
    CHECK(mmap.rfind("l<memory-map>", 0) == 0);
    CHECK(mmap.find("type=\"flash\"") != std::string::npos);

    // vFlashErase / vFlashWrite / vFlashDone
    send_rsp(sock, "vFlashErase:0,4");
    CHECK(recv_rsp(sock) == "OK");
    send_rsp(sock, std::string("vFlashWrite:0:") + std::string("\x08\x94", 2));
    CHECK(recv_rsp(sock) == "OK");
    send_rsp(sock, "vFlashDone");
    CHECK(recv_rsp(sock) == "OK");
    CHECK(machine->bus().flash_words()[0] == 0x9408U);

    // Z2/Z3/Z4 data watchpoint registration and removal
    send_rsp(sock, "Z2,800100,1");
    CHECK(recv_rsp(sock) == "OK");
    send_rsp(sock, "Z3,800101,1");
    CHECK(recv_rsp(sock) == "OK");
    send_rsp(sock, "Z4,800102,1");
    CHECK(recv_rsp(sock) == "OK");
    send_rsp(sock, "z2,800100,1");
    CHECK(recv_rsp(sock) == "OK");
    send_rsp(sock, "z3,800101,1");
    CHECK(recv_rsp(sock) == "OK");
    send_rsp(sock, "z4,800102,1");
    CHECK(recv_rsp(sock) == "OK");

    ::close(sock);
    machine->disable_gdb();
}
#endif
