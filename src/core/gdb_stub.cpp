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

GdbStub::GdbStub(AvrCpu& cpu, MemoryBus& bus) : cpu_(cpu), bus_(bus) {}

GdbStub::~GdbStub() {
    stop();
}

void GdbStub::start(uint16_t port) {
    if (running_) return;

    port_.store(port);
    running_ = true;
    listen_thread_ = std::thread(&GdbStub::listen_loop, this);
}

void GdbStub::stop() {
    running_ = false;
    if (server_fd_ != kInvalidSocket) {
        socket_close(server_fd_);
        server_fd_ = kInvalidSocket;
    }
    if (client_fd_ != kInvalidSocket) {
        socket_close(client_fd_);
        client_fd_ = kInvalidSocket;
    }
    if (listen_thread_.joinable()) {
        listen_thread_.join();
    }
}

void GdbStub::listen_loop() {
    server_fd_ = static_cast<socket_t>(socket(AF_INET, SOCK_STREAM, 0));
    if (!is_valid_socket(server_fd_)) return;

    int opt = 1;
    setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port_);

    if (bind(server_fd_, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::cerr << "GDB Stub bind() failed on port " << port_.load()
                  << ": " << std::strerror(socket_error()) << std::endl;
        port_.store(0);
        running_ = false;
        socket_close(server_fd_);
        server_fd_ = kInvalidSocket;
        return;
    }

    sockaddr_in bound_addr {};
    socklen_t bound_len = sizeof(bound_addr);
    if (getsockname(server_fd_, reinterpret_cast<sockaddr*>(&bound_addr), &bound_len) == 0) {
        port_.store(ntohs(bound_addr.sin_port));
    }

    if (listen(server_fd_, 1) < 0) {
        std::cerr << "GDB Stub listen() failed on port " << port_.load()
                  << ": " << std::strerror(socket_error()) << std::endl;
        port_.store(0);
        running_ = false;
        socket_close(server_fd_);
        server_fd_ = kInvalidSocket;
        return;
    }

    std::cout << "GDB Stub listening on port " << port_.load() << std::endl;

    while (running_) {
#ifdef _WIN32
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(server_fd_, &read_fds);
        struct timeval tv;
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        int sel_ret = select(0, &read_fds, nullptr, nullptr, &tv);
        if (sel_ret > 0 && FD_ISSET(server_fd_, &read_fds)) {
#else
        struct pollfd pfd {};
        pfd.fd = server_fd_;
        pfd.events = POLLIN;
        if (poll(&pfd, 1, 1000) > 0) {
#endif
            client_fd_ = accept(server_fd_, nullptr, nullptr);
            if (is_valid_socket(client_fd_)) {
                std::cout << "GDB Client connected" << std::endl;
                client_loop();
                socket_close(client_fd_);
                client_fd_ = kInvalidSocket;
            }
        }
    }
}

void GdbStub::client_loop() {
    while (running_ && client_fd_ != kInvalidSocket) {
        std::string packet = receive_packet();
        if (packet.empty()) break; // Connection closed or error

        handle_packet(packet);
    }
}

std::string GdbStub::receive_packet() {
    static constexpr size_t kMaxPacketSize = 65536U;
    char ch = 0;
    std::string packet;
    bool saw_start = false;

    // Wait for '$'
#ifdef _WIN32
    while (recv(client_fd_, &ch, 1, 0) == 1) {
#else
    while (read(client_fd_, &ch, 1) == 1) {
#endif
        if (ch == '$') { saw_start = true; break; }
        if (ch == 0x03) { // Ctrl-C
            cpu_.halt();
            send_packet("S05"); // Signal 5 = TRAP
        }
    }
    if (!saw_start) return "";

    // Read until '#' (bounded to prevent unbounded memory growth / DoS)
    bool saw_end = false;
#ifdef _WIN32
    while (recv(client_fd_, &ch, 1, 0) == 1) {
#else
    while (read(client_fd_, &ch, 1) == 1) {
#endif
        if (ch == '#') { saw_end = true; break; }
        if (packet.size() >= kMaxPacketSize) return "";
        packet += ch;
    }
    if (!saw_end) return "";

    // Read checksum (2 bytes, handling short reads)
    char sum[2] = {0, 0};
    size_t got = 0;
    while (got < 2) {
#ifdef _WIN32
        const int n = recv(client_fd_, sum + got, static_cast<int>(2 - got), 0);
#else
        const ssize_t n = read(client_fd_, sum + got, 2 - got);
#endif
        if (n <= 0) return "";
        got += static_cast<size_t>(n);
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
#ifdef _WIN32
    if (send(client_fd_, &ack, 1, 0) < 0) return "";
#else
    if (write(client_fd_, &ack, 1) < 0) return "";
#endif

    return valid ? packet : "";
}

void GdbStub::send_packet(const std::string& data) {
    if (client_fd_ == kInvalidSocket) return;
    
    std::string packet = "$" + data + "#";
    uint8_t sum = checksum(data);
    
    std::stringstream ss;
    ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(sum);
    packet += ss.str();

#ifdef _WIN32
    if (send(client_fd_, packet.c_str(), static_cast<int>(packet.length()), 0) < 0) {
#else
    if (write(client_fd_, packet.c_str(), packet.length()) < 0) {
#endif
        // Handle error if needed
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
        case 'v': // vCont or other v packet
            if (packet.find("vCont") == 0) {
                handle_vcont(packet);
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
    auto snap = cpu_.snapshot();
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
    int reg_idx = -1;
    try {
        reg_idx = std::stoi(cmd.substr(1), nullptr, 16);
    } catch (...) {
        send_packet("E01");
        return;
    }
    if (reg_idx < 0) {
        send_packet("E01");
        return;
    }
    auto snap = cpu_.snapshot();

    if (reg_idx < 32) {
        send_packet(hex_encode(&snap.gpr[reg_idx], 1));
    } else if (reg_idx == 32) {
        send_packet(hex_encode(&snap.sreg, 1));
    } else if (reg_idx == 33) {
        uint16_t sp = snap.stack_pointer;
        send_packet(hex_encode(&sp, 2));
    } else if (reg_idx == 34) {
        uint32_t pc = snap.program_counter * 2;
        send_packet(hex_encode(&pc, 4));
    } else {
        send_packet("E01");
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
    try {
        addr = std::stoull(cmd.substr(1, comma - 1), nullptr, 16);
        len = std::stoull(cmd.substr(comma + 1), nullptr, 16);
    } catch (...) {
        send_packet("E01");
        return;
    }

    constexpr uint64_t kMaxGdbMemoryRead = 4096;
    if (len > kMaxGdbMemoryRead) {
        send_packet("E01");
        return;
    }

    std::vector<uint8_t> data(static_cast<size_t>(len));
    for (uint64_t i = 0; i < len; ++i) {
        uint64_t curr_addr = addr + i;
        if (curr_addr < 0x800000) {
            // Flash Space (0x0..0x7FFFFF)
            data[static_cast<size_t>(i)] = bus_.read_program_byte(static_cast<uint32_t>(curr_addr));
        } else if (curr_addr >= 0x800000 && curr_addr < 0x810000) {
            // Data Space (0x800000..0x80FFFF)
            data[static_cast<size_t>(i)] = bus_.read_data(static_cast<uint16_t>(curr_addr - 0x800000));
        } else {
            // Unsupported or Reserved
            data[static_cast<size_t>(i)] = 0;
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

    uint32_t addr = 0;
    uint32_t len = 0;
    try {
        addr = static_cast<uint32_t>(std::stoul(cmd.substr(1, comma - 1), nullptr, 16));
        len = static_cast<uint32_t>(std::stoul(cmd.substr(comma + 1, colon - comma - 1), nullptr, 16));
    } catch (...) {
        send_packet("E01");
        return;
    }

    std::string hex_data = cmd.substr(colon + 1);
    if (static_cast<size_t>(len) > hex_data.length() / 2U) {
        send_packet("E01");
        return;
    }

    for (uint32_t i = 0; i < len; ++i) {
        const size_t offset = static_cast<size_t>(i) * 2U;
        std::string byte_hex = hex_data.substr(offset, 2);
        uint8_t val = 0;
        try {
            val = static_cast<uint8_t>(std::stoul(byte_hex, nullptr, 16));
        } catch (...) {
            send_packet("E01");
            return;
        }
        uint32_t curr_addr = addr + i;

        if (curr_addr < 0x800000) {
            // Flash write (requires NVM/SPM usually, but GDB might want to force it for patches)
            // For now, only support SRAM writes
        } else if (curr_addr >= 0x800000 && curr_addr < 0x810000) {
            bus_.write_data(static_cast<uint16_t>(curr_addr - 0x800000), val);
        }
    }

    send_packet("OK");
}

void GdbStub::handle_continue() {
    cpu_.resume();
}

void GdbStub::handle_vcont(const std::string& cmd) {
    if (cmd == "vCont?") {
        send_packet("vCont;c;s;C;S");
        return;
    }

    // vCont;c or vCont;s
    if (cmd.find("vCont;c") == 0) {
        handle_continue();
    } else if (cmd.find("vCont;s") == 0) {
        handle_step();
    } else {
        send_packet("");
    }
}

void GdbStub::handle_step() {
    cpu_.resume();
    cpu_.step();
    cpu_.halt();
    send_packet("S05");
}

void GdbStub::handle_query(const std::string& cmd) {
    if (cmd == "qSupported") {
        send_packet("PacketSize=1024;hwbreak+;swbreak+;vCont+");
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
    long long reg_idx = -1;
    try {
        reg_idx = std::stoll(cmd.substr(1, eq - 1), nullptr, 16);
    } catch (...) {
        send_packet("E01");
        return;
    }
    if (reg_idx < 0) {
        send_packet("E01");
        return;
    }
    std::string hex_val = cmd.substr(eq + 1);
    if ((hex_val.length() % 2) != 0) {
        send_packet("E01");
        return;
    }

    // Convert hex to bytes (little endian)
    std::vector<uint8_t> bytes;
    bytes.reserve(hex_val.length() / 2);
    try {
        for (size_t i = 0; i < hex_val.length(); i += 2) {
            bytes.push_back(static_cast<uint8_t>(std::stoul(hex_val.substr(i, 2), nullptr, 16)));
        }
    } catch (...) {
        send_packet("E01");
        return;
    }

    if (bytes.empty()) {
        send_packet("E01");
        return;
    }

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
    } else if (reg_idx == 34) { // PC (4 bytes, byte address)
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
    } else {
        send_packet("E01");
        return;
    }

    send_packet("OK");
}

void GdbStub::handle_breakpoint_set(const std::string& cmd) {
    // Z0,addr,kind
    size_t comma1 = cmd.find(',');
    if (comma1 == std::string::npos) { send_packet("E01"); return; }
    size_t comma2 = cmd.find(',', comma1 + 1);
    if (comma2 == std::string::npos) { send_packet("E01"); return; }
    uint32_t addr = 0;
    try {
        addr = static_cast<uint32_t>(std::stoul(cmd.substr(comma1 + 1, comma2 - comma1 - 1), nullptr, 16));
    } catch (...) {
        send_packet("E01");
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    breakpoints_.insert(addr);
    send_packet("OK");
}

void GdbStub::handle_breakpoint_remove(const std::string& cmd) {
    // z0,addr,kind
    size_t comma1 = cmd.find(',');
    if (comma1 == std::string::npos) { send_packet("E01"); return; }
    size_t comma2 = cmd.find(',', comma1 + 1);
    if (comma2 == std::string::npos) { send_packet("E01"); return; }
    uint32_t addr = 0;
    try {
        addr = static_cast<uint32_t>(std::stoul(cmd.substr(comma1 + 1, comma2 - comma1 - 1), nullptr, 16));
    } catch (...) {
        send_packet("E01");
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    breakpoints_.erase(addr);
    send_packet("OK");
}

void GdbStub::on_instruction(u32 address, u16 opcode, std::string_view mnemonic) {
    (void)opcode;
    (void)mnemonic;
    
    uint32_t byte_addr = address * 2;
    std::lock_guard<std::mutex> lock(mutex_);
    if (breakpoints_.count(byte_addr)) {
        cpu_.halt();
        send_packet("S05");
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
