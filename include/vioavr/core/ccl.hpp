#pragma once

#include "vioavr/core/types.hpp"
#include "vioavr/core/device.hpp"
#include "vioavr/core/io_peripheral.hpp"
#include <vector>
#include <array>

namespace vioavr::core {

class MemoryBus;

/**
 * @brief Configurable Custom Logic (CCL) for modern AVR devices.
 * Implements programmable logic LUTs and sequential stages.
 */
class Ccl : public IoPeripheral {
public:
    explicit Ccl(const CclDescriptor& desc);
    ~Ccl() noexcept;

    void reset() noexcept override;
    void tick(u64 elapsed_cycles) noexcept override;

    [[nodiscard]] std::string_view name() const noexcept override { return "CCL"; }
    u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;
    void set_memory_bus(MemoryBus* bus) noexcept override;
    void set_event_system(class EventSystem* evsys) noexcept override;
    void set_pin_mux(class PinMux* pm) noexcept;

    [[nodiscard]] bool pending_interrupt_request(InterruptRequest& request) const noexcept override;

    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;

    // Logic Interface
    bool get_lut_output(u8 index) const noexcept { return outputs_[index]; }
    bool get_seq_output(u8 index) const noexcept { return seq_state_[index]; }
    
    // External Input Interface (Pins)
    void set_pin_input(u8 lut_index, u8 input_index, bool level) noexcept;

private:
    const CclDescriptor desc_;
    MemoryBus* bus_ {nullptr};
    class EventSystem* evsys_ {nullptr};
    class PinMux* pin_mux_ {nullptr};

    class Tca* tca0_ {nullptr};
    std::array<class Tcb*, 4> tcbs_ {nullptr, nullptr, nullptr, nullptr};
    class Ac8x* ac0_ {nullptr};

    u8 ctrla_ {0x00};
    std::array<u8, 4> seqctrl_ {};
    std::array<u8, 4> intctrl_ {};
    std::array<u8, 4> intflags_ {};

    struct LutState {
        u8 ctrla {0x00};
        u8 ctrlb {0x00};
        u8 ctrlc {0x00};
        u8 truth {0x00};
        
        // Input state (0=IN0, 1=IN1, 2=IN2)
        std::array<bool, 3> inputs {false, false, false};

        // Event User indices
        u8 user_a_index {0xFF};
        u8 user_b_index {0xFF};
    };
    std::vector<LutState> luts_ {};
    std::vector<u8> outputs_ {};
    std::vector<u8> raw_outputs_ {};
    std::vector<u8> prev_outputs_ {};
    std::vector<u8> prev_raw_outputs_ {};
    std::vector<u8> prev_luts_in2_ {};
    
    // State for sequential logic (SEQ0, SEQ1)
    std::array<bool, 2> seq_state_ {};
    // Filter / edge detector state per LUT
    std::vector<u8> filter_history_ {};
    std::vector<u8> filtered_outputs_ {};
    std::vector<u8> edge_prev_ {};

    std::array<AddressRange, 12> ranges_ {};
    
    void update_logic(bool clock_filters = false) noexcept;
    void update_routing() noexcept;
    void update_interrupt_state() noexcept;
    bool compute_lut(u8 index) const noexcept;
};

} // namespace vioavr::core
