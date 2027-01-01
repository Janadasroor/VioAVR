#pragma once

#include "vioavr/core/bridge_shm.hpp"
#include "vioavr/core/viospice.hpp"
#include "vioavr/core/vcd_writer.hpp"
#include <string>
#include <thread>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>

namespace vioavr::core {

class GdbStub;

class BridgeShmServer {
public:
    BridgeShmServer(const DeviceDescriptor& device, std::string instance_name = "default");
    ~BridgeShmServer();

    void run_loop();
    void stop();

    void start_gdb(uint16_t port);

private:
    std::string shm_name_;
    int shm_fd_ {-1};
    VioBridgeShm* shm_ {nullptr};
    
    VioSpice avr_;
    std::unique_ptr<GdbStub> gdb_stub_;
    std::unique_ptr<VcdWriter> vcd_writer_;
    std::atomic<bool> running_ {false};
    std::mutex loop_mutex_;
    std::condition_variable loop_cv_;
    int active_loops_ {0};
    uint32_t last_pc_ {0};

    void handle_step();
    void handle_command(uint32_t cmd);
    void update_state_to_shm();
};

} // namespace vioavr::core
