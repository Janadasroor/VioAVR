#pragma once

#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/pin_change_interrupt.hpp"
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/cpu_control.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/gdb_stub.hpp"
#include "vioavr/core/trace_buffer.hpp"
#include "vioavr/core/tracing.hpp"

#include <memory>
#include <string_view>
#include <vector>

namespace vioavr::core {

class ClkCtrl;
class SigRow;
class UserRow;

/**
 * @brief Represents a complete AVR microcontroller instance with its peripherals.
 */
class Machine {
public:
    explicit Machine(const DeviceDescriptor& device);
    ~Machine();

    // Prevent copying
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    /**
     * @brief Factory method to create a machine for a specific device name.
     */
    static std::unique_ptr<Machine> create_for_device(std::string_view name);

    /**
     * @brief Get the underlying CPU.
     */
    [[nodiscard]] AvrCpu& cpu() noexcept { return *cpu_; }
    [[nodiscard]] const AvrCpu& cpu() const noexcept { return *cpu_; }

    /**
     * @brief Get the memory bus.
     */
    [[nodiscard]] MemoryBus& bus() noexcept { return *bus_; }
    [[nodiscard]] const MemoryBus& bus() const noexcept { return *bus_; }

    /**
     * @brief Get the pin mux.
     */
    [[nodiscard]] PinMux& pin_mux() noexcept { return *pin_mux_; }

    /**
     * @brief Get the event system.
     */
    [[nodiscard]] EventSystem* event_system() noexcept;

    /**
     * @brief Get the clock controller (AVR8X/Dx/Ex).
     */
    [[nodiscard]] ClkCtrl* clk_ctrl() noexcept;

    /**
     * @brief Get the port multiplexer (AVR8X/Dx/Ex).
     */
    [[nodiscard]] PortMux* port_mux() noexcept { return port_mux_; }

    /**
     * @brief Get the signature row peripheral (if mapped).
     */
    [[nodiscard]] SigRow* sig_row() noexcept;

    /**
     * @brief Get the user row peripheral (if mapped).
     */
    [[nodiscard]] UserRow* user_row() noexcept;

    /**
     * @brief Manually add a peripheral (useful for testing custom/mock devices).
     */
    void add_peripheral(std::unique_ptr<IoPeripheral> peripheral) noexcept;

    /**
     * @brief Get the analog signal bank.
     */
    [[nodiscard]] AnalogSignalBank& analog_signal_bank() noexcept { return analog_signal_bank_; }
    [[nodiscard]] const AnalogSignalBank& analog_signal_bank() const noexcept { return analog_signal_bank_; }

    /**
     * @brief Reset the machine and all its peripherals.
     */
    void reset(ResetCause cause = ResetCause::power_on) noexcept;

    /**
     * @brief Step the simulation by one instruction or one sleep cycle.
     */
    void step() noexcept { cpu_->step(); }

    /**
     * @brief Run the simulation for a number of cycles.
     */
    void run(u64 cycles) noexcept { cpu_->run(cycles); }

    /**
     * @brief Enable GDB debugging on specified port.
     */
    void enable_gdb(uint16_t port);
    void disable_gdb();
    [[nodiscard]] bool is_gdb_enabled() const { return gdb_stub_ != nullptr; }
    [[nodiscard]] uint16_t gdb_port() const { return gdb_stub_ ? gdb_stub_->port() : 0; }
    void run_gdb(u64 cycles);

    /**
     * @brief Enable/Disable high-speed trace buffer.
     */
    void enable_trace_buffer(size_t capacity = 10000);
    void disable_trace_buffer();
    void add_trace_hook(ITraceHook* hook) { trace_mux_.add_hook(hook); }
    void remove_trace_hook(ITraceHook* hook) { trace_mux_.remove_hook(hook); }
    [[nodiscard]] std::vector<CpuSnapshot> trace_history() const;

    /**
     * @brief Get a GPIO port by name.
     */
    [[nodiscard]] GpioPort* get_port(std::string_view name) noexcept;

    /**
     * @brief Get all peripherals of a specific type.
     */
    template <typename T>
    [[nodiscard]] std::vector<T*> peripherals_of_type() noexcept {
        std::vector<T*> result;
        for (auto& p : owned_peripherals_) {
            if (auto* typed = dynamic_cast<T*>(p.get())) {
                result.push_back(typed);
            }
        }
        return result;
    }

private:
    void initialize_peripherals();
    void wire_peripherals();

    const DeviceDescriptor& device_;
    std::unique_ptr<MemoryBus> bus_;
    std::unique_ptr<AvrCpu> cpu_;
    std::unique_ptr<PinMux> pin_mux_;
    AnalogSignalBank analog_signal_bank_;
    PinChangeInterruptSharedState pcint_shared_state_ {};
    PortMux* port_mux_{nullptr};
    std::unique_ptr<GdbStub> gdb_stub_;
    std::unique_ptr<TraceBuffer> trace_buffer_;
    TraceMultiplexer trace_mux_;

    std::vector<std::unique_ptr<IoPeripheral>> owned_peripherals_;
    std::vector<GpioPort*> ports_;
};

} // namespace vioavr::core
