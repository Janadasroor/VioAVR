#include "vioavr/core/bridge_shm_client.hpp"
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <limits>
#include <stdexcept>
#include <semaphore.h>

namespace vioavr::core {

BridgeShmClient::BridgeShmClient(std::string instance_name)
    : shm_name_(is_valid_shm_instance_name(instance_name) ? ("/vioavr_shm_" + instance_name) : "")
{
}

BridgeShmClient::~BridgeShmClient() {
    disconnect();
}

bool BridgeShmClient::connect() {
    if (shm_name_.empty()) return false;
    shm_fd_ = shm_open(shm_name_.c_str(), O_RDWR, 0600);
    if (shm_fd_ < 0) return false;

    struct stat st {};
    if (fstat(shm_fd_, &st) != 0 || st.st_size < 0 || static_cast<size_t>(st.st_size) < sizeof(VioBridgeShm)) {
        close(shm_fd_);
        shm_fd_ = -1;
        return false;
    }

    shm_ = static_cast<VioBridgeShm*>(mmap(nullptr, sizeof(VioBridgeShm),
                                         PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd_, 0));
    
    if (shm_ == MAP_FAILED) {
        shm_ = nullptr;
        close(shm_fd_);
        shm_fd_ = -1;
        return false;
    }

    if (shm_->magic != VIOAVR_BRIDGE_MAGIC || shm_->version != VIOAVR_BRIDGE_VERSION) {
        disconnect();
        return false;
    }

    return true;
}

void BridgeShmClient::disconnect() {
    if (shm_) {
        munmap(shm_, sizeof(VioBridgeShm));
        shm_ = nullptr;
    }
    if (shm_fd_ >= 0) {
        close(shm_fd_);
        shm_fd_ = -1;
    }
}

void BridgeShmClient::reset() {
    if (shm_) {
        shm_->command.fetch_or(BRIDGE_CMD_RESET);
        signal_and_wait();
    }
}

void BridgeShmClient::load_hex(const std::string& path) {
    if (shm_) {
        std::memset(shm_->command_arg, 0, sizeof(shm_->command_arg));
        std::strncpy(shm_->command_arg, path.c_str(), sizeof(shm_->command_arg) - 1);
        shm_->command.fetch_or(BRIDGE_CMD_LOAD_HEX);
        signal_and_wait();
    }
}

void BridgeShmClient::signal_and_wait() {
    if (!shm_) return;
    sem_post(&shm_->sem_req);
#if defined(__APPLE__)
    // macOS does not provide sem_timedwait; poll with sem_trywait up to 5 seconds.
    for (int elapsed_ms = 0; elapsed_ms < 5000; ++elapsed_ms) {
        if (sem_trywait(&shm_->sem_ack) == 0) {
            return;
        }
        if (errno == EINTR) continue;
        if (errno != EAGAIN) return;
        if (shm_->status.load() != BridgeStatus::Running) {
            return;
        }
        usleep(1000);
    }
#else
    struct timespec ts {};
    if (clock_gettime(CLOCK_REALTIME, &ts) == -1) {
        return;
    }
    ts.tv_sec += 5;
    while (sem_timedwait(&shm_->sem_ack, &ts) == -1) {
        if (errno == EINTR) continue;
        if (errno == ETIMEDOUT) {
            if (shm_->status.load() != BridgeStatus::Running) {
                break;
            }
            // One-shot timeout to avoid hanging indefinitely on crashed server
            break;
        }
        break;
    }
#endif
}

void BridgeShmClient::step(double delta_time_seconds) {
    if (!shm_) return;
    shm_->request_duration = delta_time_seconds;
    shm_->request_cycles = 0;
    signal_and_wait();
}

void BridgeShmClient::step_cycles(uint64_t cycles) {
    if (!shm_) return;
    shm_->request_cycles = cycles;
    shm_->request_duration = 0.0;
    signal_and_wait();
}

void BridgeShmClient::set_frequency(double hz) {
    if (shm_) shm_->clock_frequency = hz;
}

void BridgeShmClient::set_digital_input(uint32_t pin_index, bool level) {
    if (shm_ && pin_index < 128) {
        shm_->analog_inputs[pin_index] = std::numeric_limits<float>::quiet_NaN();
        shm_->digital_inputs[pin_index] = level ? 1 : 0;
    }
}

void BridgeShmClient::set_analog_input(uint8_t channel, float voltage) {
    if (shm_ && channel < 128) {
        shm_->analog_inputs[channel] = voltage;
    }
}

void BridgeShmClient::set_thresholds(uint32_t pin_index, float vih, float vil) {
    if (shm_ && pin_index < 128) {
        shm_->vih_threshold[pin_index] = vih;
        shm_->vil_threshold[pin_index] = vil;
    }
}

bool BridgeShmClient::get_digital_output(uint32_t pin_index) const {
    if (shm_ && pin_index < 128) {
        return shm_->digital_outputs[pin_index] != 0;
    }
    return false;
}

double BridgeShmClient::get_analog_output(uint8_t channel) const {
    if (shm_ && channel < 32) {
        return shm_->analog_outputs[channel];
    }
    return 0.0;
}

void BridgeShmClient::set_status(BridgeStatus status) {
    if (shm_) {
        shm_->status.store(status);
        // If status changed to Quit, we still need to post to unblock server
        if (status == BridgeStatus::Quit) {
            sem_post(&shm_->sem_req);
        }
    }
}

BridgeStatus BridgeShmClient::get_status() const {
    return shm_ ? shm_->status.load() : BridgeStatus::Error;
}

uint64_t BridgeShmClient::get_total_cycles() const {
    return shm_ ? shm_->telemetry.total_cycles : 0;
}

uint8_t BridgeShmClient::get_core_state() const {
    return shm_ ? shm_->telemetry.core_state : 0;
}

uint16_t BridgeShmClient::get_current_instruction() const {
    return shm_ ? shm_->telemetry.current_instruction_word : 0;
}

AvrCpuState BridgeShmClient::get_cpu_state() const {
    if (shm_) return shm_->cpu_state;
    return {};
}

} // namespace vioavr::core
 
