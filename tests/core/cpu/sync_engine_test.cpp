#include "doctest.h"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/device.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/sync_engine.hpp"
#include "vioavr/core/devices/atmega328p.hpp"

#include <thread>
#include <chrono>
#include <atomic>
#include <mutex>
#include <condition_variable>

namespace {
class NotifyingSyncEngine final : public vioavr::core::SyncEngine {
public:
    explicit NotifyingSyncEngine(std::unique_ptr<vioavr::core::SyncEngine> inner)
        : inner_(std::move(inner)) {}

    void on_reset() noexcept override {
        inner_->on_reset();
        std::lock_guard lock(mutex_);
        pause_count_ = 0;
    }

    void on_cycles_advanced(vioavr::core::u64 total_cycles, vioavr::core::u64 delta_cycles) noexcept override {
        inner_->on_cycles_advanced(total_cycles, delta_cycles);
    }

    [[nodiscard]] bool should_pause(vioavr::core::u64 total_cycles) const noexcept override {
        return inner_->should_pause(total_cycles);
    }

    void wait_until_resumed() override {
        {
            std::lock_guard lock(mutex_);
            ++pause_count_;
        }
        cv_.notify_all();
        inner_->wait_until_resumed();
    }

    void on_pin_state_changed(const vioavr::core::PinStateChange& change) noexcept override {
        inner_->on_pin_state_changed(change);
    }

    void resume() override {
        inner_->resume();
    }

    [[nodiscard]] std::vector<vioavr::core::PinStateChange> consume_pin_changes() override {
        return inner_->consume_pin_changes();
    }

    bool wait_for_pause_count(int expected, std::chrono::milliseconds timeout = std::chrono::milliseconds(2000)) {
        std::unique_lock lock(mutex_);
        return cv_.wait_for(lock, timeout, [this, expected] { return pause_count_ >= expected; });
    }

private:
    std::unique_ptr<vioavr::core::SyncEngine> inner_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    int pause_count_ {0};
};
}  // namespace

TEST_CASE("SyncEngine Quantum and Pause/Resume Test")
{
    using namespace vioavr::core;

    MemoryBus bus {devices::atmega328p};
    AvrCpu cpu {bus};

    // Create a sync engine with a quantum of 100 cycles
    NotifyingSyncEngine sync_engine {create_fixed_quantum_sync_engine(100)};
    cpu.set_sync_engine(&sync_engine);

    // Load a simple NOP loop
    std::vector<u16> program(300, 0x0000);
    bus.load_flash(program);
    cpu.reset();

    SUBCASE("Single Quantum Pause") {
        std::atomic<bool> cpu_finished {false};
        std::thread cpu_thread([&]() {
            cpu.run(150);
            cpu_finished = true;
        });

        REQUIRE(sync_engine.wait_for_pause_count(1));
        CHECK(cpu.cycles() == 100);
        CHECK(cpu.state() == CpuState::paused);

        sync_engine.resume();
        cpu_thread.join();

        CHECK(cpu.cycles() == 150);
        CHECK(cpu_finished);
    }

    SUBCASE("Multi-Quantum Pause") {
        cpu.reset();
        std::atomic<bool> cpu_finished {false};
        std::thread cpu_thread([&]() {
            cpu.run(250);
            cpu_finished = true;
        });

        // Pause 1 at 100
        REQUIRE(sync_engine.wait_for_pause_count(1));
        CHECK(cpu.cycles() == 100);
        CHECK(cpu.state() == CpuState::paused);
        sync_engine.resume();

        // Pause 2 at 200
        REQUIRE(sync_engine.wait_for_pause_count(2));
        CHECK(cpu.cycles() == 200);
        CHECK(cpu.state() == CpuState::paused);
        sync_engine.resume();

        cpu_thread.join();
        CHECK(cpu.cycles() == 250);
        CHECK(cpu_finished);
    }
}
