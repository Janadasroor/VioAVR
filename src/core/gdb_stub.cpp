#include "vioavr/core/gdb_stub.hpp"
#include "vioavr/core/logger.hpp"
#include "vioavr/core/machine.hpp"
#include <iostream>
#include <sstream>
#include <iomanip>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <unistd.h>
#include <sys/socket.h>
#include <poll.h>
#endif

namespace vioavr::core {

namespace {

bool parse_strict_hex_u64(const std::string& s, uint64_t& out) {
    if (s.empty()) return false;
    uint64_t val = 0;
    for (char c : s) {
        uint64_t digit = 0;
        if (c >= '0' && c <= '9') {
            digit = static_cast<uint64_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = static_cast<uint64_t>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = static_cast<uint64_t>(c - 'A' + 10);
        } else {
            return false;
        }
        if (val > (UINT64_MAX >> 4)) return false;
        val = (val << 4) | digit;
    }
    out = val;
    return true;
}

bool parse_strict_hex_byte(const std::string& s, size_t offset, uint8_t& out) {
    if (offset + 2 > s.size()) return false;
    uint64_t val = 0;
    if (!parse_strict_hex_u64(s.substr(offset, 2), val) || val > 0xFFU) return false;
    out = static_cast<uint8_t>(val);
    return true;
}

} // namespace

GdbStub::GdbStub(AvrCpu& cpu, MemoryBus& bus) : cpu_(cpu), bus_(bus) {}

GdbStub::~GdbStub() {
    stop();
}

void GdbStub::run_locked(u64 cycles) {
    std::lock_guard<std::mutex> lock(cpu_mutex_);
    if (cpu_.state() == CpuState::running) {
        cpu_.run(cycles);
    }
}

void GdbStub::start(uint16_t port) {
    if (running_) return;
    if (listen_thread_.joinable()) {
        listen_thread_.join();
    }

    port_.store(port);
    running_ = true;
    listen_thread_ = std::thread(&GdbStub::listen_loop, this);
}

void GdbStub::stop() {
    running_ = false;
    // Wake up any blocked accept()/poll()/read() in listen_thread_ via shutdown()
    // BEFORE joining; only close() descriptors after listen_thread_ has exited
    // to avoid concurrent close-vs-read/poll races on POSIX.
    {
        std::lock_guard<std::mutex> lock(socket_mutex_);
        socket_t sfd = server_fd_.load();
        if (sfd != kInvalidSocket) {
#ifndef _WIN32
            shutdown(sfd, SHUT_RDWR);
#else
            shutdown(sfd, SD_BOTH);
#endif
        }
        socket_t cfd = client_fd_.load();
        if (cfd != kInvalidSocket) {
#ifndef _WIN32
            shutdown(cfd, SHUT_RDWR);
#else
            shutdown(cfd, SD_BOTH);
#endif
        }
    }
    if (listen_thread_.joinable()) {
        listen_thread_.join();
    }
    {
        std::lock_guard<std::mutex> lock(socket_mutex_);
        socket_t sfd = server_fd_.exchange(kInvalidSocket);
        if (sfd != kInvalidSocket) {
            socket_close(sfd);
        }
        socket_t cfd = client_fd_.exchange(kInvalidSocket);
        if (cfd != kInvalidSocket) {
            socket_close(cfd);
        }
    }
}

void GdbStub::listen_loop() {
    socket_t sfd = static_cast<socket_t>(socket(AF_INET, SOCK_STREAM, 0));
    if (!is_valid_socket(sfd)) return;
    server_fd_.store(sfd);

    int opt = 1;
    setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port_);

    if (bind(sfd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::cerr << "GDB Stub bind() failed on port " << port_.load()
                  << ": " << std::strerror(socket_error()) << std::endl;
        port_.store(0);
        running_ = false;
        socket_t cur = server_fd_.exchange(kInvalidSocket);
        if (cur != kInvalidSocket) socket_close(cur);
        return;
    }

    sockaddr_in bound_addr {};
    socklen_t bound_len = sizeof(bound_addr);
    if (getsockname(sfd, reinterpret_cast<sockaddr*>(&bound_addr), &bound_len) == 0) {
        port_.store(ntohs(bound_addr.sin_port));
    }

    if (listen(sfd, 1) < 0) {
        std::cerr << "GDB Stub listen() failed on port " << port_.load()
                  << ": " << std::strerror(socket_error()) << std::endl;
        port_.store(0);
        running_ = false;
        socket_t cur = server_fd_.exchange(kInvalidSocket);
        if (cur != kInvalidSocket) socket_close(cur);
        return;
    }

    std::cout << "GDB Stub listening on port " << port_.load() << std::endl;

    while (running_) {
        socket_t cur_sfd = server_fd_.load();
        if (!is_valid_socket(cur_sfd)) break;
#ifdef _WIN32
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(cur_sfd, &read_fds);
        struct timeval tv;
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        int sel_ret = select(0, &read_fds, nullptr, nullptr, &tv);
        if (sel_ret > 0 && FD_ISSET(cur_sfd, &read_fds)) {
#else
        struct pollfd pfd {};
        pfd.fd = cur_sfd;
        pfd.events = POLLIN;
        if (poll(&pfd, 1, 1000) > 0) {
#endif
            socket_t cfd = accept(cur_sfd, nullptr, nullptr);
            if (is_valid_socket(cfd)) {
                {
                    std::lock_guard<std::mutex> lock(socket_mutex_);
                    client_fd_.store(cfd);
                }
                std::cout << "GDB Client connected" << std::endl;
                client_loop();
                {
                    std::lock_guard<std::mutex> lock(socket_mutex_);
                    socket_t old_cfd = client_fd_.exchange(kInvalidSocket);
                    if (old_cfd != kInvalidSocket) socket_close(old_cfd);
                }
            }
        }
    }
}

void GdbStub::client_loop() {
    static constexpr int kMaxConsecutiveNacks = 16;
    int consecutive_nacks = 0;
    while (running_ && client_fd_.load() != kInvalidSocket) {
        std::string packet;
        bool checksum_error = false;
        if (!receive_packet(packet, checksum_error)) {
            if (checksum_error && ++consecutive_nacks < kMaxConsecutiveNacks) {
                continue; // NACK sent; retry next packet
            }
            break; // Connection closed, too many NACKs, or fatal error
        }

        consecutive_nacks = 0;
        handle_packet(packet);
    }
}

std::string GdbStub::rsp_unescape(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '}' && i + 1 < raw.size()) {
            out.push_back(static_cast<char>(raw[i + 1] ^ 0x20));
            ++i;
        } else {
            out.push_back(raw[i]);
        }
    }
    return out;
}

bool GdbStub::receive_packet(std::string& out_packet, bool& out_checksum_error) {
    static constexpr size_t kMaxPacketSize = 65536U;
    out_packet.clear();
    out_checksum_error = false;
    socket_t cfd = client_fd_.load();
    if (cfd == kInvalidSocket) return false;

    auto read_one = [&](char& c) -> bool {
        while (running_) {
            socket_t cur = client_fd_.load();
            if (cur == kInvalidSocket) return false;
#ifdef _WIN32
            fd_set read_fds;
            FD_ZERO(&read_fds);
            FD_SET(cur, &read_fds);
            struct timeval tv;
            tv.tv_sec = 0;
            tv.tv_usec = 100000;
            const int ready = select(0, &read_fds, nullptr, nullptr, &tv);
            if (ready == 0) continue;
            if (ready < 0) {
                if (socket_error() == WSAEINTR) continue;
                return false;
            }
            const int n = recv(cur, &c, 1, 0);
            if (n == 1) return true;
            if (n == 0) return false;
            if (socket_error() == WSAEINTR) continue;
            return false;
#else
            struct pollfd pfd {};
            pfd.fd = cur;
            pfd.events = POLLIN;
            const int ready = poll(&pfd, 1, 100);
            if (ready == 0) continue;
            if (ready < 0) {
                if (errno == EINTR) continue;
                return false;
            }
            const ssize_t n = read(cur, &c, 1);
            if (n == 1) return true;
            if (n == 0) return false;
            if (errno == EINTR) continue;
            return false;
#endif
        }
        return false;
    };

    char ch = 0;
    std::string packet;
    bool saw_start = false;

    // Wait for '$'
    while (read_one(ch)) {
        if (ch == '$') { saw_start = true; break; }
        if (ch == 0x03) { // Ctrl-C
            {
                std::lock_guard<std::mutex> lock(cpu_mutex_);
                cpu_.halt();
            }
            waiting_for_stop_.store(false);
            send_packet("S05"); // Signal 5 = TRAP
        }
    }
    if (!saw_start) return false;

    // Read until '#' (bounded to prevent unbounded memory growth / DoS)
    bool saw_end = false;
    while (read_one(ch)) {
        if (ch == '#') { saw_end = true; break; }
        if (packet.size() >= kMaxPacketSize) return false;
        packet += ch;
    }
    if (!saw_end) return false;

    // Read checksum (2 bytes, handling short reads & EINTR)
    char sum[2] = {0, 0};
    for (size_t got = 0; got < 2; ++got) {
        if (!read_one(sum[got])) return false;
    }

    auto hex_val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    const int hi = hex_val(sum[0]);
    const int lo = hex_val(sum[1]);
    const bool valid = (hi >= 0 && lo >= 0 &&
                        static_cast<uint8_t>((hi << 4) | lo) == checksum(packet));

    // Send ACK ('+') on valid checksum or NACK ('-') on mismatch
    const char ack = valid ? '+' : '-';
    {
        std::lock_guard<std::mutex> sock_lock(socket_mutex_);
        std::lock_guard<std::mutex> slock(send_mutex_);
        socket_t cur = client_fd_.load();
        if (cur == kInvalidSocket) return false;
#ifdef _WIN32
        if (send(cur, &ack, 1, 0) < 0) return false;
#else
        ssize_t n = -1;
        do { n = write(cur, &ack, 1); } while (n < 0 && errno == EINTR);
        if (n < 0) return false;
#endif
    }

    if (!valid) {
        out_checksum_error = true;
        return false;
    }
    out_packet = rsp_unescape(packet);
    return true;
}

void GdbStub::send_packet(const std::string& data) {
    std::lock_guard<std::mutex> sock_lock(socket_mutex_);
    std::lock_guard<std::mutex> slock(send_mutex_);
    socket_t cfd = client_fd_.load();
    if (cfd == kInvalidSocket) return;
    
    std::string packet = "$" + data + "#";
    uint8_t sum = checksum(data);
    
    std::stringstream ss;
    ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(sum);
    packet += ss.str();

    size_t sent = 0;
    while (sent < packet.length()) {
#ifdef _WIN32
        const int n = send(cfd, packet.c_str() + sent, static_cast<int>(packet.length() - sent), 0);
        if (n < 0) {
            if (socket_error() == WSAEINTR) continue;
            break;
        }
#else
        const ssize_t n = write(cfd, packet.c_str() + sent, packet.length() - sent);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
#endif
        if (n == 0) break;
        sent += static_cast<size_t>(n);
    }
}

void GdbStub::handle_packet(const std::string& packet) {
    if (packet.empty()) return;

    char cmd = packet[0];
    switch (cmd) {
        case '?': // Last signal
            send_packet("S05");
            break;
        case 'g': // Read all registers
            handle_register_read_all();
            break;
        case 'm': // Read memory
            handle_memory_read(packet);
            break;
        case 'M': // Write memory
            handle_memory_write(packet);
            break;
        case 'p': // Read single register
            handle_register_read_single(packet);
            break;
        case 'P': // Write single register
            handle_register_write_single(packet);
            break;
        case 'c': // Continue
            handle_continue();
            break;
        case 's': // Step
            handle_step();
            break;
        case 'Z': // Set breakpoint
            handle_breakpoint_set(packet);
            break;
        case 'z': // Remove breakpoint
            handle_breakpoint_remove(packet);
            break;
        case 'v': // vCont, vFlash*, or other v packet
            if (packet.find("vCont") == 0) {
                handle_vcont(packet);
            } else if (packet.rfind("vFlash", 0) == 0) {
                handle_vflash(packet);
            } else {
                send_packet("");
            }
            break;
        case 'q': // Query
            handle_query(packet);
            break;
        default:
            send_packet(""); // Not supported
            break;
    }
}

void GdbStub::handle_register_read_all() {
    decltype(cpu_.snapshot()) snap{};
    {
        std::lock_guard<std::mutex> lock(cpu_mutex_);
        snap = cpu_.snapshot();
    }
    std::string res;
    
    // R0..R31 (32 bytes)
    res += hex_encode(snap.gpr.data(), 32);
    
    // SREG (1 byte)
    res += hex_encode(&snap.sreg, 1);
    
    // SP (2 bytes)
    uint16_t sp = snap.stack_pointer;
    res += hex_encode(&sp, 2);
    
    // PC (4 bytes)
    uint32_t pc = snap.program_counter * 2; // GDB likes byte-addresses for PC
    res += hex_encode(&pc, 4);

    send_packet(res);
}

void GdbStub::handle_register_read_single(const std::string& cmd) {
    // p<hex_index>
    if (cmd.size() < 2) {
        send_packet("E01");
        return;
    }
    uint64_t reg_idx = 0;
    if (!parse_strict_hex_u64(cmd.substr(1), reg_idx) || reg_idx > 34) {
        send_packet("E01");
        return;
    }
    decltype(cpu_.snapshot()) snap{};
    {
        std::lock_guard<std::mutex> lock(cpu_mutex_);
        snap = cpu_.snapshot();
    }

    if (reg_idx < 32) {
        send_packet(hex_encode(&snap.gpr[static_cast<size_t>(reg_idx)], 1));
    } else if (reg_idx == 32) {
        send_packet(hex_encode(&snap.sreg, 1));
    } else if (reg_idx == 33) {
        uint16_t sp = snap.stack_pointer;
        send_packet(hex_encode(&sp, 2));
    } else {
        uint32_t pc = snap.program_counter * 2;
        send_packet(hex_encode(&pc, 4));
    }
}

void GdbStub::handle_memory_read(const std::string& cmd) {
    // m<addr>,<len>
    size_t comma = cmd.find(',');
    if (comma == std::string::npos || comma <= 1 || comma + 1 >= cmd.size()) {
        send_packet("E01");
        return;
    }
    uint64_t addr = 0;
    uint64_t len = 0;
    if (!parse_strict_hex_u64(cmd.substr(1, comma - 1), addr) ||
        !parse_strict_hex_u64(cmd.substr(comma + 1), len)) {
        send_packet("E01");
        return;
    }

    constexpr uint64_t kMaxGdbMemoryRead = 4096;
    if (len > kMaxGdbMemoryRead) {
        send_packet("E01");
        return;
    }

    std::vector<uint8_t> data(static_cast<size_t>(len), 0);
    const auto& dev = bus_.device();
    {
        std::lock_guard<std::mutex> lock(cpu_mutex_);
        for (uint64_t i = 0; i < len; ++i) {
            if (addr > UINT64_MAX - i) {
                data[static_cast<size_t>(i)] = 0;
                continue;
            }
            uint64_t curr_addr = addr + i;
            if (curr_addr < 0x800000) {
                // Flash Space (0x0..0x7FFFFF)
                data[static_cast<size_t>(i)] = bus_.read_program_byte(static_cast<uint32_t>(curr_addr));
            } else if (curr_addr >= 0x800000 && curr_addr < 0x810000) {
                // Data Space (0x800000..0x80FFFF)
                data[static_cast<size_t>(i)] = bus_.read_data(static_cast<uint16_t>(curr_addr - 0x800000));
            } else if (curr_addr >= 0x810000 && dev.mapped_eeprom.size > 0 &&
                       (curr_addr - 0x810000) < dev.mapped_eeprom.size &&
                       (static_cast<uint64_t>(dev.mapped_eeprom.data_start) + (curr_addr - 0x810000)) <= 0xFFFFULL) {
                const u16 eep_addr = static_cast<u16>(dev.mapped_eeprom.data_start + (curr_addr - 0x810000));
                data[static_cast<size_t>(i)] = bus_.read_data(eep_addr);
            } else {
                // Unsupported or Reserved
                data[static_cast<size_t>(i)] = 0;
            }
        }
    }

    send_packet(hex_encode(data.data(), data.size()));
}

void GdbStub::handle_memory_write(const std::string& cmd) {
    // M<addr>,<len>:<data_hex>
    size_t comma = cmd.find(',');
    size_t colon = cmd.find(':');
    if (comma == std::string::npos || colon == std::string::npos || comma <= 1 || colon <= comma + 1) {
        send_packet("E01");
        return;
    }

    uint64_t addr64 = 0;
    uint64_t len64 = 0;
    if (!parse_strict_hex_u64(cmd.substr(1, comma - 1), addr64) ||
        !parse_strict_hex_u64(cmd.substr(comma + 1, colon - comma - 1), len64) ||
        addr64 > UINT32_MAX || len64 > 4096U) {
        send_packet("E01");
        return;
    }
    const uint32_t addr = static_cast<uint32_t>(addr64);
    const uint32_t len = static_cast<uint32_t>(len64);

    std::string hex_data = cmd.substr(colon + 1);
    if (hex_data.length() != static_cast<size_t>(len) * 2U) {
        send_packet("E01");
        return;
    }

    const auto& dev = bus_.device();
    std::vector<uint8_t> bytes;
    bytes.reserve(static_cast<size_t>(len));
    for (uint32_t i = 0; i < len; ++i) {
        const size_t offset = static_cast<size_t>(i) * 2U;
        uint8_t val = 0;
        if (!parse_strict_hex_byte(hex_data, offset, val)) {
            send_packet("E01");
            return;
        }
        const uint64_t curr_addr = static_cast<uint64_t>(addr) + static_cast<uint64_t>(i);
        const bool in_data = (curr_addr >= 0x800000ULL && curr_addr < 0x810000ULL);
        const bool in_eeprom = (curr_addr >= 0x810000ULL && dev.mapped_eeprom.size > 0 &&
                                (curr_addr - 0x810000ULL) < dev.mapped_eeprom.size &&
                                (static_cast<uint64_t>(dev.mapped_eeprom.data_start) + (curr_addr - 0x810000ULL)) <= 0xFFFFULL);
        if (!in_data && !in_eeprom) {
            send_packet("E01");
            return;
        }
        bytes.push_back(val);
    }

    {
        std::lock_guard<std::mutex> lock(cpu_mutex_);
        for (uint32_t i = 0; i < len; ++i) {
            const uint32_t curr_addr = addr + i;
            if (curr_addr >= 0x800000U && curr_addr < 0x810000U) {
                bus_.write_data(static_cast<uint16_t>(curr_addr - 0x800000U), bytes[static_cast<size_t>(i)]);
            } else {
                const uint64_t eep_off = static_cast<uint64_t>(curr_addr - 0x810000U);
                if (static_cast<uint64_t>(dev.mapped_eeprom.data_start) + eep_off <= 0xFFFFULL) {
                    const u16 eep_addr = static_cast<u16>(dev.mapped_eeprom.data_start + eep_off);
                    bus_.write_data(eep_addr, bytes[static_cast<size_t>(i)]);
                }
            }
        }
    }

    send_packet("OK");
}

void GdbStub::handle_continue() {
    waiting_for_stop_.store(true);
    std::lock_guard<std::mutex> lock(cpu_mutex_);
    cpu_.resume();
}

void GdbStub::handle_vcont(const std::string& cmd) {
    if (cmd == "vCont?") {
        send_packet("vCont;c;s");
        return;
    }

    // Require exact vCont;c / vCont;s or action followed by ':' / ';' separator
    if (cmd == "vCont;c" || cmd.rfind("vCont;c:", 0) == 0 || cmd.rfind("vCont;c;", 0) == 0) {
        handle_continue();
    } else if (cmd == "vCont;s" || cmd.rfind("vCont;s:", 0) == 0 || cmd.rfind("vCont;s;", 0) == 0) {
        handle_step();
    } else {
        send_packet("");
    }
}

void GdbStub::handle_vflash(const std::string& cmd) {
    if (cmd.rfind("vFlashErase:", 0) == 0) {
        const size_t colon = cmd.find(':');
        const size_t comma = cmd.find(',', colon + 1);
        if (comma == std::string::npos || comma <= colon + 1 || comma + 1 >= cmd.size()) {
            send_packet("E01");
            return;
        }
        uint64_t addr64 = 0, len64 = 0;
        if (!parse_strict_hex_u64(cmd.substr(colon + 1, comma - colon - 1), addr64) ||
            !parse_strict_hex_u64(cmd.substr(comma + 1), len64) ||
            addr64 > 0x7FFFFFU || len64 > 0x800000U) {
            send_packet("E01");
            return;
        }
        std::lock_guard<std::mutex> lock(cpu_mutex_);
        const uint32_t start_word = static_cast<uint32_t>(addr64 / 2U);
        const uint32_t end_word = static_cast<uint32_t>((addr64 + len64 + 1U) / 2U);
        for (uint32_t w = start_word; w < end_word && w < bus_.flash_size_words(); ++w) {
            bus_.write_program_word(w, 0xFFFFU);
        }
        send_packet("OK");
    } else if (cmd.rfind("vFlashWrite:", 0) == 0) {
        const size_t colon1 = cmd.find(':');
        const size_t colon2 = cmd.find(':', colon1 + 1);
        if (colon2 == std::string::npos || colon2 <= colon1 + 1) {
            send_packet("E01");
            return;
        }
        uint64_t addr64 = 0;
        if (!parse_strict_hex_u64(cmd.substr(colon1 + 1, colon2 - colon1 - 1), addr64) ||
            addr64 > 0x7FFFFFU) {
            send_packet("E01");
            return;
        }
        const std::string data = cmd.substr(colon2 + 1);
        std::lock_guard<std::mutex> lock(cpu_mutex_);
        for (size_t i = 0; i < data.size(); ++i) {
            const uint64_t byte_addr = addr64 + i;
            const uint32_t word_addr = static_cast<uint32_t>(byte_addr >> 1U);
            if (word_addr >= bus_.flash_size_words()) break;
            u16 word = bus_.flash_words()[word_addr];
            const u8 b = static_cast<u8>(data[i]);
            if ((byte_addr & 1U) == 0U) {
                word = static_cast<u16>((word & 0xFF00U) | b);
            } else {
                word = static_cast<u16>((word & 0x00FFU) | (static_cast<u16>(b) << 8U));
            }
            bus_.write_program_word(word_addr, word);
        }
        send_packet("OK");
    } else if (cmd == "vFlashDone") {
        send_packet("OK");
    } else {
        send_packet("");
    }
}

void GdbStub::handle_step() {
    {
        std::lock_guard<std::mutex> lock(cpu_mutex_);
        cpu_.resume();
        cpu_.step();
        cpu_.halt();
    }
    waiting_for_stop_.store(false);
    send_packet("S05");
}

void GdbStub::handle_query(const std::string& cmd) {
    if (cmd.rfind("qSupported", 0) == 0) {
        send_packet("PacketSize=2000;hwbreak+;swbreak+;vCont+;qXfer:memory-map:read+");
    } else if (cmd.rfind("qXfer:memory-map:read::", 0) == 0) {
        const std::string args = cmd.substr(std::strlen("qXfer:memory-map:read::"));
        const size_t comma = args.find(',');
        if (comma == std::string::npos || comma == 0 || comma + 1 >= args.size()) {
            send_packet("E01");
            return;
        }
        uint64_t offset = 0, length = 0;
        if (!parse_strict_hex_u64(args.substr(0, comma), offset) ||
            !parse_strict_hex_u64(args.substr(comma + 1), length)) {
            send_packet("E01");
            return;
        }
        const auto& dev = bus_.device();
        const uint32_t flash_bytes = bus_.flash_size_words() * 2U;
        const uint32_t block_size = dev.flash_page_size > 0
                                        ? static_cast<uint32_t>(dev.flash_page_size) * 2U
                                        : 128U;
        const auto sram_rng = dev.sram_range();
        const uint32_t ram_start = 0x800000U + sram_rng.begin;
        const uint32_t ram_len = dev.sram_bytes > 0 ? static_cast<uint32_t>(dev.sram_bytes) : 0x10000U;
        std::ostringstream xml;
        xml << "<memory-map>"
            << "<memory type=\"flash\" start=\"0x0\" length=\"0x" << std::hex << flash_bytes << "\">"
            << "<property name=\"blocksize\">0x" << block_size << "</property>"
            << "</memory>"
            << "<memory type=\"ram\" start=\"0x" << ram_start << "\" length=\"0x" << ram_len << "\"/>";
        if (dev.mapped_eeprom.size > 0) {
            xml << "<memory type=\"ram\" start=\"0x" << (0x800000U + dev.mapped_eeprom.data_start)
                << "\" length=\"0x" << dev.mapped_eeprom.size << "\"/>";
        }
        xml << "</memory-map>";
        const std::string body = xml.str();
        if (offset >= body.size()) {
            send_packet("l");
        } else {
            const size_t chunk = static_cast<size_t>(std::min<uint64_t>(length, body.size() - offset));
            const char prefix = (offset + chunk >= body.size()) ? 'l' : 'm';
            send_packet(prefix + body.substr(static_cast<size_t>(offset), chunk));
        }
    } else if (cmd.find("qAttached") == 0) {
        send_packet("1");
    } else if (cmd.find("qfThreadInfo") == 0) {
        send_packet("m1");
    } else if (cmd.find("qsThreadInfo") == 0) {
        send_packet("l");
    } else if (cmd.find("qC") == 0) {
        send_packet("QC1");
    } else {
        send_packet("");
    }
}

void GdbStub::handle_register_write_single(const std::string& cmd) {
    // P<reg>=<val_hex>
    size_t eq = cmd.find('=');
    if (eq == std::string::npos || eq <= 1 || eq + 1 >= cmd.size()) {
        send_packet("E01");
        return;
    }
    uint64_t reg_idx = 0;
    if (!parse_strict_hex_u64(cmd.substr(1, eq - 1), reg_idx) || reg_idx > 34) {
        send_packet("E01");
        return;
    }
    std::string hex_val = cmd.substr(eq + 1);
    if (hex_val.empty() || (hex_val.length() % 2) != 0) {
        send_packet("E01");
        return;
    }

    // Convert hex to bytes (little endian)
    std::vector<uint8_t> bytes;
    bytes.reserve(hex_val.length() / 2);
    for (size_t i = 0; i < hex_val.length(); i += 2) {
        uint8_t b = 0;
        if (!parse_strict_hex_byte(hex_val, i, b)) {
            send_packet("E01");
            return;
        }
        bytes.push_back(b);
    }

    std::lock_guard<std::mutex> lock(cpu_mutex_);
    if (reg_idx < 32) {
        cpu_.registers()[static_cast<size_t>(reg_idx)] = bytes[0];
    } else if (reg_idx == 32) { // SREG (1 byte)
        cpu_.set_sreg(bytes[0]);
    } else if (reg_idx == 33) { // SP (2 bytes)
        if (bytes.size() < 2) {
            send_packet("E01");
            return;
        }
        uint16_t sp = static_cast<uint16_t>(bytes[0] | (bytes[1] << 8));
        cpu_.set_stack_pointer(sp);
    } else { // reg_idx == 34: PC (4 bytes, byte address)
        uint32_t pc = 0;
        if (bytes.size() >= 4) {
            pc = static_cast<uint32_t>(bytes[0]) |
                 (static_cast<uint32_t>(bytes[1]) << 8) |
                 (static_cast<uint32_t>(bytes[2]) << 16) |
                 (static_cast<uint32_t>(bytes[3]) << 24);
        } else if (bytes.size() >= 2) {
            pc = static_cast<uint32_t>(bytes[0]) |
                 (static_cast<uint32_t>(bytes[1]) << 8);
        } else {
            send_packet("E01");
            return;
        }
        cpu_.set_program_counter(pc / 2);
    }

    send_packet("OK");
}

void GdbStub::handle_breakpoint_set(const std::string& cmd) {
    // Z<type>,addr,kind
    if (cmd.size() < 4) { send_packet("E01"); return; }
    const char type = cmd[1];
    if (type < '0' || type > '4') {
        send_packet(""); // Unsupported watchpoint type
        return;
    }
    if (cmd[2] != ',') { send_packet("E01"); return; }
    size_t comma2 = cmd.find(',', 3);
    if (comma2 == std::string::npos || comma2 == 3 || comma2 + 1 >= cmd.size()) {
        send_packet("E01");
        return;
    }
    uint64_t addr64 = 0;
    uint64_t kind64 = 0;
    if (!parse_strict_hex_u64(cmd.substr(3, comma2 - 3), addr64) ||
        addr64 > UINT32_MAX ||
        !parse_strict_hex_u64(cmd.substr(comma2 + 1), kind64)) {
        send_packet("E01");
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (type == '0' || type == '1') {
        breakpoints_.insert(static_cast<uint32_t>(addr64));
    } else {
        const uint64_t raw_addr = (addr64 >= 0x800000ULL) ? (addr64 - 0x800000ULL) : addr64;
        if (raw_addr > 0xFFFFULL) {
            send_packet("E01");
            return;
        }
        const u16 data_addr = static_cast<u16>(raw_addr);
        if (type == '2' || type == '4') write_watchpoints_.insert(data_addr);
        if (type == '3' || type == '4') read_watchpoints_.insert(data_addr);
    }
    send_packet("OK");
}

void GdbStub::handle_breakpoint_remove(const std::string& cmd) {
    // z<type>,addr,kind
    if (cmd.size() < 4) { send_packet("E01"); return; }
    const char type = cmd[1];
    if (type < '0' || type > '4') {
        send_packet(""); // Unsupported watchpoint type
        return;
    }
    if (cmd[2] != ',') { send_packet("E01"); return; }
    size_t comma2 = cmd.find(',', 3);
    if (comma2 == std::string::npos || comma2 == 3 || comma2 + 1 >= cmd.size()) {
        send_packet("E01");
        return;
    }
    uint64_t addr64 = 0;
    uint64_t kind64 = 0;
    if (!parse_strict_hex_u64(cmd.substr(3, comma2 - 3), addr64) ||
        addr64 > UINT32_MAX ||
        !parse_strict_hex_u64(cmd.substr(comma2 + 1), kind64)) {
        send_packet("E01");
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (type == '0' || type == '1') {
        breakpoints_.erase(static_cast<uint32_t>(addr64));
    } else {
        const uint64_t raw_addr = (addr64 >= 0x800000ULL) ? (addr64 - 0x800000ULL) : addr64;
        if (raw_addr > 0xFFFFULL) {
            send_packet("E01");
            return;
        }
        const u16 data_addr = static_cast<u16>(raw_addr);
        if (type == '2' || type == '4') write_watchpoints_.erase(data_addr);
        if (type == '3' || type == '4') read_watchpoints_.erase(data_addr);
    }
    send_packet("OK");
}

void GdbStub::on_instruction(u32 address, u16 opcode, std::string_view mnemonic) {
    (void)opcode;
    (void)mnemonic;
    
    uint32_t byte_addr = address * 2;
    bool hit = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        hit = (breakpoints_.count(byte_addr) != 0);
    }
    if (hit) {
        cpu_.halt();
        bool expected = true;
        if (waiting_for_stop_.compare_exchange_strong(expected, false)) {
            send_packet("S05");
        }
    }
}

void GdbStub::on_memory_read(u16 address, u8 value) {
    (void)value;
    bool hit = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        hit = (read_watchpoints_.count(address) != 0);
    }
    if (hit && waiting_for_stop_.load()) {
        cpu_.halt();
        bool expected = true;
        if (waiting_for_stop_.compare_exchange_strong(expected, false)) {
            std::ostringstream ss;
            ss << "T05rwatch:" << std::hex << (0x800000U + address) << ";";
            send_packet(ss.str());
        }
    }
}

void GdbStub::on_memory_write(u16 address, u8 value) {
    (void)value;
    bool hit = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        hit = (write_watchpoints_.count(address) != 0);
    }
    if (hit && waiting_for_stop_.load()) {
        cpu_.halt();
        bool expected = true;
        if (waiting_for_stop_.compare_exchange_strong(expected, false)) {
            std::ostringstream ss;
            ss << "T05watch:" << std::hex << (0x800000U + address) << ";";
            send_packet(ss.str());
        }
    }
}

uint8_t GdbStub::checksum(const std::string& data) {
    uint8_t sum = 0;
    for (char c : data) sum += static_cast<uint8_t>(c);
    return sum;
}

std::string GdbStub::hex_encode(const void* data, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    std::stringstream ss;
    for (size_t i = 0; i < len; ++i) {
        ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(p[i]);
    }
    return ss.str();
}

} // namespace vioavr::core
