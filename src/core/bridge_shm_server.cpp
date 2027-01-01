#include "vioavr/core/bridge_shm_server.hpp"
#ifndef _WIN32
#include "vioavr/core/gdb_stub.hpp"
#endif
#include "vioavr/core/lcd_controller.hpp"
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cmath>
#include <iostream>
#include <cstring>
#include <filesystem>
#include <limits>
#include <stdexcept>

namespace vioavr::core {

BridgeShmServer::BridgeShmServer(const DeviceDescriptor& device, std::string instance_name)
    : shm_name_("/vioavr_shm_" + instance_name), avr_(device) {
    if (!is_valid_shm_instance_name(instance_name)) {
        throw std::invalid_argument("Invalid SHM instance name: " + instance_name);
    }

    // 1. Create Shared Memory (owner read/write only)
    shm_fd_ = shm_open(shm_name_.c_str(), O_CREAT | O_RDWR, 0600);
    if (shm_fd_ == -1) {
        throw std::runtime_error("Failed to create shared memory: " + shm_name_);
    }

    const size_t size = sizeof(VioBridgeShm);
    bool sem_req_init = false;
    bool sem_ack_init = false;
    auto cleanup_on_error = [&]() {
        if (sem_ack_init) sem_destroy(&shm_->sem_ack);
        if (sem_req_init) sem_destroy(&shm_->sem_req);
        if (shm_ && shm_ != MAP_FAILED) {
            munmap(shm_, size);
            shm_ = nullptr;
        } else {
            shm_ = nullptr;
        }
        if (shm_fd_ != -1) {
            close(shm_fd_);
            shm_fd_ = -1;
            shm_unlink(shm_name_.c_str());
        }
    };

    try {
        if (ftruncate(shm_fd_, size) == -1) {
            throw std::runtime_error("Failed to size shared memory");
        }

        shm_ = static_cast<VioBridgeShm*>(mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd_, 0));
        if (shm_ == MAP_FAILED) {
            shm_ = nullptr;
            throw std::runtime_error("Failed to map shared memory");
        }

        // 2. Initialize Struct
        shm_->magic = VIOAVR_BRIDGE_MAGIC;
        shm_->version = VIOAVR_BRIDGE_VERSION;
        shm_->status.store(BridgeStatus::Idle);
        shm_->command.store(0);
        shm_->request_cycles = 0;

        shm_->digital_inputs.fill(0);
        shm_->digital_outputs.fill(0);
        shm_->analog_inputs.fill(std::numeric_limits<float>::quiet_NaN());
        const double vdd = (device.operating_voltage_v > 0.0) ? device.operating_voltage_v : 5.0;
        shm_->vih_threshold.fill(static_cast<float>(0.6 * vdd));
        shm_->vil_threshold.fill(static_cast<float>(0.3 * vdd));
        shm_->analog_outputs.fill(0.0f);
        
        // Initialize semaphores
        if (sem_init(&shm_->sem_req, 1, 0) == -1) {
            throw std::runtime_error("Failed to init req semaphore");
        }
        sem_req_init = true;
        if (sem_init(&shm_->sem_ack, 1, 0) == -1) {
            throw std::runtime_error("Failed to init ack semaphore");
        }
        sem_ack_init = true;
    } catch (...) {
        cleanup_on_error();
        throw;
    }

    // Setup default pin mapping matching XSpice/VioAVR standard
    if (avr_.bus().device().name == "ATmega3290A" || avr_.bus().device().name == "ATmega3290P") {
        for (int i = 0; i < 8; i++) avr_.add_pin_mapping("PORTA", i, i);
        for (int i = 0; i < 8; i++) avr_.add_pin_mapping("PORTC", i, 8 + i);
        for (int i = 0; i < 8; i++) avr_.add_pin_mapping("PORTD", i, 16 + i);
    } else {
        for (int i = 0; i < 8; i++) avr_.add_pin_mapping("PORTB", i, i);
        for (int i = 0; i < 8; i++) avr_.add_pin_mapping("PORTC", i, 8 + i);
        for (int i = 0; i < 8; i++) avr_.add_pin_mapping("PORTD", i, 16 + i);
    }

    // VCD tracing is opt-in via TOGGLE_VCD command so constructing a server
    // does not unconditionally create or truncate "trace.vcd".

    std::cout << "VioAVR Shm Bridge Server started at " << shm_name_ << std::endl;
}

BridgeShmServer::~BridgeShmServer() {
    stop();
    {
        std::unique_lock<std::mutex> lock(loop_mutex_);
        loop_cv_.wait(lock, [this] { return active_loops_ == 0; });
    }
    if (shm_) {
        sem_destroy(&shm_->sem_req);
        sem_destroy(&shm_->sem_ack);
        munmap(shm_, sizeof(VioBridgeShm));
        shm_ = nullptr;
    }
    if (shm_fd_ != -1) {
        close(shm_fd_);
        shm_fd_ = -1;
        shm_unlink(shm_name_.c_str());
    }
}

void BridgeShmServer::start_gdb(uint16_t port) {
    if (!gdb_stub_) {
        gdb_stub_ = std::make_unique<GdbStub>(avr_.cpu(), avr_.bus());
        avr_.add_trace_hook(gdb_stub_.get());
    }
    gdb_stub_->start(port);
}

void BridgeShmServer::stop() {
    running_ = false;
    // Release any waiting clients or self
    if (shm_) {
        sem_post(&shm_->sem_req);
    }
}

void BridgeShmServer::run_loop() {
    struct LoopGuard {
        BridgeShmServer& self;
        explicit LoopGuard(BridgeShmServer& s) : self(s) {
            std::lock_guard<std::mutex> lock(self.loop_mutex_);
            ++self.active_loops_;
        }
        ~LoopGuard() {
            std::lock_guard<std::mutex> lock(self.loop_mutex_);
            --self.active_loops_;
            if (self.active_loops_ == 0) {
                self.loop_cv_.notify_all();
            }
        }
    } guard(*this);

    running_ = true;
    shm_->status.store(BridgeStatus::Running);

    while (running_) {
        // Wait for request from Client (Simulator)
        if (sem_wait(&shm_->sem_req) == -1) {
            if (errno == EINTR) continue;
            break;
        }

        if (!running_) break;

        // Check for Quit status from client
        if (shm_->status.load() == BridgeStatus::Quit) {
            running_ = false;
            sem_post(&shm_->sem_ack);
            break;
        }

        // Process based on command or step
        uint32_t cmd = shm_->command.exchange(0);
        if (cmd != 0) {
            handle_command(cmd);
        } else {
            handle_step();
        }

        // Signal completion
        shm_->sync_counter.fetch_add(1);
        sem_post(&shm_->sem_ack);
    }

    shm_->status.store(BridgeStatus::Idle);
}

void BridgeShmServer::handle_step() {
    // 1. Sync inputs from SHM to VioSpice
    for (uint32_t i = 0; i < 128; ++i) {
        // High-fidelity threshold evaluation (Hysteresis/Schmitt Trigger)
        // Only apply when an explicit finite analog input voltage is set.
        float v = shm_->analog_inputs[i];
        if (std::isfinite(v)) {
            float vih = shm_->vih_threshold[i];
            float vil = shm_->vil_threshold[i];
            if (vih > 0.0f || vil > 0.0f) {
                if (v >= vih) shm_->digital_inputs[i] = 1;
                else if (v <= vil) shm_->digital_inputs[i] = 0;
                // Between vil and vih, status remains unchanged (hysteresis)
            }
            // Direct analog inputs (ADC/Signal Bank)
            avr_.set_external_voltage(i, v);
        }

        avr_.set_external_pin(i, shm_->digital_inputs[i] ? PinLevel::high : PinLevel::low);
    }

    // 2. Step the CPU
    const double raw_freq = shm_->clock_frequency;
    if (std::isfinite(raw_freq) && raw_freq >= 1.0 && raw_freq <= 1e9) {
        avr_.set_frequency(raw_freq);
    }

    last_pc_ = avr_.cpu().program_counter();
    // Use request_duration if provided, else request_cycles
    const double req_dur = shm_->request_duration;
    if (std::isfinite(req_dur) && req_dur > 0.0 && req_dur <= 10.0) {
        avr_.step_duration(req_dur);
    } else if (req_dur == 0.0 && shm_->request_cycles > 0) {
        const double freq = (std::isfinite(raw_freq) && raw_freq >= 1.0 && raw_freq <= 1e9)
                                ? raw_freq
                                : 16000000.0;
        const double cycle_dur = static_cast<double>(shm_->request_cycles) / freq;
        if (std::isfinite(cycle_dur) && cycle_dur > 0.0 && cycle_dur <= 10.0) {
            avr_.step_duration(cycle_dur);
        }
    } else if (req_dur == 0.0) {
        // Default quantum if no cycles specified
        avr_.step_duration(1000.0 / 16000000.0);
    }

    // 3. Export direct analog outputs (DAC) AFTER stepping
    auto analog_outs = avr_.get_analog_outputs();
    for (size_t i = 0; i < analog_outs.size() && i < 32; ++i) {
        shm_->analog_outputs[i] = static_cast<float>(analog_outs[i]);
    }

    // 4. Sync digital outputs from VioSpice to SHM
    auto changes = avr_.consume_pin_changes();
    for (const auto& ch : changes) {
        auto ext_id = avr_.get_external_id(ch.port_name, ch.bit_index);
        if (ext_id && *ext_id < 128) {
            shm_->digital_outputs[*ext_id] = ch.level ? 1 : 0;
        }
    }
    
    // Update VCD if active
    if (vcd_writer_) {
        const double freq = avr_.frequency() > 0.0 ? avr_.frequency() : 16000000.0;
        vcd_writer_->next_timestamp(avr_.cpu().cycles() * (1000000000.0 / freq));
        for (uint32_t i = 0; i < 32; ++i) { // Log first 32 pins for now
            std::string code = "p";
            code += std::to_string(i);
            vcd_writer_->update_signal(code, shm_->digital_outputs[i]);
        }
        vcd_writer_->update_signal("pc", avr_.cpu().program_counter());
    }

    // Update CPU State for UI
    update_state_to_shm();
}

void BridgeShmServer::handle_command(uint32_t cmd) {
    if (cmd & BRIDGE_CMD_RESET) { // RESET
        std::cout << "[DEBUG] Received command: RESET" << std::endl;
        avr_.reset();
        last_pc_ = 0;
    }
    if (cmd & BRIDGE_CMD_LOAD_HEX) { // LOAD_HEX
        const size_t path_len = strnlen(shm_->command_arg, sizeof(shm_->command_arg));
        std::string hex_path(shm_->command_arg, path_len);
        std::cout << "[DEBUG] Received command: LOAD_HEX path='" << hex_path << "'" << std::endl;
        std::error_code ec;
        const std::filesystem::path fs_path(hex_path);
        bool has_parent_ref = false;
        for (const auto& part : fs_path) {
            if (part == "..") {
                has_parent_ref = true;
                break;
            }
        }
        const bool valid_path = !hex_path.empty() && !has_parent_ref &&
                                std::filesystem::is_regular_file(fs_path, ec) && !ec;
        if (!valid_path) {
            std::cout << "[DEBUG] Load HEX rejected invalid path: '" << hex_path << "'" << std::endl;
        } else {
            bool ok = avr_.load_hex(hex_path);
            std::cout << "[DEBUG] Load HEX success status: " << (ok ? "SUCCESS" : "FAILED") << std::endl;
            if (ok) {
                avr_.reset();
                last_pc_ = 0;
            }
        }
    }
    if (cmd & BRIDGE_CMD_TOGGLE_VCD) { // TOGGLE_VCD
        if (!vcd_writer_) {
            vcd_writer_ = std::make_unique<VcdWriter>("trace.vcd");
            for (int i = 0; i < 32; i++) {
                const std::string idx = std::to_string(i);
                std::string name = "pin_";
                name += idx;
                std::string code = "p";
                code += idx;
                vcd_writer_->add_signal(name, 1, code);
            }
            vcd_writer_->add_signal("pc", 16, "pc");
            vcd_writer_->write_header();
            std::cout << "VCD Tracing enabled -> trace.vcd" << std::endl;
        } else {
            vcd_writer_.reset();
            std::cout << "VCD Tracing disabled" << std::endl;
        }
    }
    update_state_to_shm();
}

void BridgeShmServer::update_state_to_shm() {
    auto& cp = avr_.cpu();
    shm_->cpu_state.pc = cp.program_counter();
    shm_->cpu_state.last_pc = last_pc_;
    shm_->cpu_state.sp = cp.stack_pointer();
    shm_->cpu_state.sreg = cp.sreg();
    shm_->cpu_state.rampz = cp.rampz();
    shm_->cpu_state.eind = cp.eind();
    
    auto regs = cp.registers();
    for (int i = 0; i < 32; i++) {
        shm_->cpu_state.gprs[i] = regs[i];
    }

    const double freq = avr_.frequency() > 0.0 ? avr_.frequency() : 16000000.0;
    shm_->telemetry.total_cycles = cp.cycles();
    shm_->telemetry.total_time_ns = static_cast<uint64_t>(static_cast<double>(cp.cycles()) * (1000000000.0 / freq));
    shm_->telemetry.core_state = static_cast<uint8_t>(cp.state());
    shm_->telemetry.current_instruction_word = avr_.bus().read_program_word(cp.program_counter());
    
    // Update Flags
    shm_->telemetry.flags = (cp.state() == CpuState::halted) ? TELEMETRY_FLAG_BREAKPOINT : 0;
    if (avr_.bus().analysis_freeze_requested()) {
        shm_->telemetry.flags |= TELEMETRY_FLAG_ANALYSIS_FREEZE;
        avr_.bus().clear_analysis_freeze_request();
    }

    // LCD Sync
    if (auto* lcd = avr_.lcd()) {
        shm_->lcd.enabled = lcd->is_enabled();
        shm_->lcd.duty = lcd->duty_cycle();
        shm_->lcd.segments = lcd->active_segments();
        
        const auto& data = lcd->display_data();
        for (size_t i = 0; i < data.size() && i < 20; ++i) {
            shm_->lcd.display_data[i] = data[i];
        }
    } else {
        shm_->lcd.enabled = 0;
    }
}

} // namespace vioavr::core
