#pragma once

#include "vioavr/core/device.hpp"
#include "vioavr/core/io_peripheral.hpp"
#include <vector>
#include <array>
#include <string>

namespace vioavr::core {

class PinMux;

class Twi final : public IoPeripheral {
public:
    explicit Twi(std::string_view name, const TwiDescriptor& descriptor,
                 PinMux* pin_mux = nullptr) noexcept;

    void set_pin_mux(PinMux* pin_mux) noexcept { pin_mux_ = pin_mux; }

    void set_memory_bus(MemoryBus* bus) noexcept override { bus_ = bus; }

    [[nodiscard]] std::string_view name() const noexcept override;
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;

    void reset() noexcept override;
    void tick(u64 elapsed_cycles) noexcept override;
    [[nodiscard]] u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;
    [[nodiscard]] bool pending_interrupt_request(InterruptRequest& request) const noexcept override;
    [[nodiscard]] bool consume_interrupt_request(InterruptRequest& request) noexcept override;
    [[nodiscard]] bool supports_interrupt_mask() const noexcept override { return true; }

    // Host-side API for TWI simulation
    void set_rx_buffer(const std::vector<u8>& data) noexcept;
    [[nodiscard]] const std::vector<u8>& tx_buffer() const noexcept;
    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] bool check_twi_address(u8 address) const noexcept override;
    void on_twi_match(u8 address) noexcept override;
    [[nodiscard]] bool twi_match_acked() const noexcept override { return sla_acked_; }
    [[nodiscard]] bool on_twi_data(u8 data) noexcept override;
    void on_twi_stop() noexcept override;
    // Test injection: arbitration lost (0x38) / bus error (0x00).
    void force_arbitration_lost() noexcept;
    void force_bus_error() noexcept;

private:
    void set_status(u8 status) noexcept { twsr_ = static_cast<u8>((twsr_ & 0x03U) | (status & 0xF8U)); }
    void complete_step() noexcept;
    void handle_master_step() noexcept;
    void handle_slave_step() noexcept;
    // Clock-stretch pin modeling (slave holds SCL low while stretching).
    [[nodiscard]] bool pins_mapped() const noexcept;
    void hold_scl() noexcept;
    void release_scl() noexcept;
    [[nodiscard]] bool scl_held_by_other() noexcept;

    std::string name_;
    TwiDescriptor desc_;
    MemoryBus* bus_ {};
    PinMux* pin_mux_ {};
    std::vector<AddressRange> ranges_;

    enum class Mode {
        idle,
        master_tx,
        master_rx,
        slave_tx,
        slave_rx
    };

    u8 twbr_ {};
    u8 twsr_ {};
    u8 twar_ {};
    u8 twdr_ {};
    u8 twcr_ {};
    u8 twamr_ {};
    
    Mode mode_ {Mode::idle};
    u32 step_cycles_left_ {};
    bool interrupt_pending_ {};
    bool sla_matched_ {false};
    bool general_call_matched_ {false};
    bool sla_acked_ {true};
    bool master_target_self_ {false};
    bool holding_scl_ {false};
    
    std::vector<u8> rx_buffer_ {};
    std::size_t rx_idx_ {0};
    std::vector<u8> tx_buffer_ {};
    [[nodiscard]] bool power_reduction_enabled() const noexcept;
    void update_interrupt_state() noexcept;
};

}  // namespace vioavr::core
