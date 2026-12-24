#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "vioavr/core/bridge_shm.hpp"

using namespace vioavr::core;

namespace {

std::string json_escape(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (unsigned char c : input) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
                break;
        }
    }
    return out;
}

} // namespace

int main(int argc, char** argv) {
    const char* shm_name = "/vioavr_shm_default";
    if (argc > 1) shm_name = argv[1];

    int fd = shm_open(shm_name, O_RDWR, 0666);
    if (fd == -1) {
        std::cerr << "{\"error\": \"Failed to open SHM: " << json_escape(shm_name) << "\"}" << std::endl;
        return 1;
    }

    struct stat st {};
    if (fstat(fd, &st) != 0 || st.st_size < static_cast<off_t>(sizeof(VioBridgeShm))) {
        std::cerr << "{\"error\": \"SHM size mismatch or fstat failed\"}" << std::endl;
        close(fd);
        return 1;
    }

    VioBridgeShm* shm = static_cast<VioBridgeShm*>(
        mmap(nullptr, sizeof(VioBridgeShm), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)
    );
    if (shm == MAP_FAILED) {
        std::cerr << "{\"error\": \"Failed to map SHM\"}" << std::endl;
        close(fd);
        return 1;
    }

    if (shm->magic != VIOAVR_BRIDGE_MAGIC) {
        std::cerr << "{\"error\": \"Invalid SHM magic\"}" << std::endl;
        munmap(shm, sizeof(VioBridgeShm));
        close(fd);
        return 1;
    }

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line == "EXIT") break;

        if (line.rfind("CMD ", 0) == 0) {
            // Format: CMD <type> [arg]
            std::string sub = line.substr(4);
            size_t space = sub.find(' ');
            std::string type_str = (space == std::string::npos) ? sub : sub.substr(0, space);
            uint32_t type = 0;
            bool valid_cmd = false;
            try {
                size_t parsed = 0;
                unsigned long val = std::stoul(type_str, &parsed, 10);
                if (parsed == type_str.size() && val <= UINT32_MAX) {
                    type = static_cast<uint32_t>(val);
                    valid_cmd = true;
                }
            } catch (const std::exception&) {
                valid_cmd = false;
            }

            if (valid_cmd) {
                if (type == 1) { // RESET
                    shm->command.store(1);
                    sem_post(&shm->sem_req);
                } else if (type == 2) { // LOAD
                    if (space != std::string::npos) {
                        std::string arg = sub.substr(space + 1);
                        if (!arg.empty()) {
                            std::strncpy(shm->command_arg, arg.c_str(), sizeof(shm->command_arg) - 1);
                            shm->command_arg[sizeof(shm->command_arg) - 1] = '\0';
                            shm->command.store(2);
                            sem_post(&shm->sem_req);
                        }
                    }
                } else if (type == 4) { // STEP
                    shm->request_cycles = 1000;
                    sem_post(&shm->sem_req);
                } else if (type == 8) { // RUN
                    shm->request_cycles = 16000;
                    sem_post(&shm->sem_req);
                } else if (type == 16) { // VCD
                    shm->command.fetch_xor(1U << 16); // Toggle bit 16 atomically
                    sem_post(&shm->sem_req);
                }
            }
        }

        // Always output state
        std::cout << "{"
                  << "\"status\": " << static_cast<uint32_t>(shm->status.load()) << ","
                  << "\"sync_counter\": " << shm->sync_counter.load() << ","
                  << "\"cpu\": {"
                  << "\"pc\": " << shm->cpu_state.pc << ","
                  << "\"sp\": " << shm->cpu_state.sp << ","
                  << "\"sreg\": " << static_cast<int>(shm->cpu_state.sreg) << ","
                  << "\"gprs\": [";
        for (int i = 0; i < 32; i++) {
            std::cout << static_cast<int>(shm->cpu_state.gprs[i]) << (i < 31 ? "," : "");
        }
        std::cout << "],"
                  << "\"cycles\": " << shm->telemetry.total_cycles << ","
                  << "\"core_state\": " << static_cast<int>(shm->telemetry.core_state) << ","
                  << "\"flags\": " << static_cast<int>(shm->telemetry.flags)
                  << "},"
                  << "\"digital_outputs\": [";
        for (int i = 0; i < 128; i++) {
            std::cout << static_cast<int>(shm->digital_outputs[i]) << (i < 127 ? "," : "");
        }
        std::cout << "],"
                  << "\"analog_outputs\": [";
        for (int i = 0; i < 32; i++) {
            const float val = shm->analog_outputs[i];
            std::cout << (std::isfinite(val) ? val : 0.0f) << (i < 31 ? "," : "");
        }
        std::cout << "],"
                  << "\"lcd\": {"
                  << "\"enabled\": " << static_cast<int>(shm->lcd.enabled) << ","
                  << "\"duty\": " << static_cast<int>(shm->lcd.duty) << ","
                  << "\"segments\": " << static_cast<int>(shm->lcd.segments) << ","
                  << "\"data\": [";
        for (int i = 0; i < 20; i++) {
            std::cout << static_cast<int>(shm->lcd.display_data[i]) << (i < 19 ? "," : "");
        }
        std::cout << "]}"
                  << "}" << std::endl;
    }

    munmap(shm, sizeof(VioBridgeShm));
    close(fd);
    return 0;
}
