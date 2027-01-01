#pragma once

#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/device.hpp"
#include <string>
#include <array>

namespace vioavr::core {

class PortMux;

class Spi8x : public IoPeripheral {
public:
    explicit Spi8x(const Spi8xDescriptor& descriptor) noexcept;
    virtual ~Spi8x() override = default;

    virtual std::string_view name() const noexcept override { return "SPI8X"; }
    virtual std::span<const AddressRange> mapped_ranges() const noexcept override;
    virtual ClockDomain clock_domain() const noexcept override { return ClockDomain::io; }

    virtual void reset() noexcept override;
    virtual void tick(u64 elapsed_cycles) noexcept override;
    virtual u8 read(u16 address) noexcept override;
    virtual void write(u16 address, u8 value) noexcept override;
    virtual bool pending_interrupt_request(InterruptRequest& request) const noexcept override;
    virtual bool consume_interrupt_request(InterruptRequest& request) noexcept override;
    
    void set_event_system(class EventSystem* evsys) noexcept override;
    void set_port_mux(class PortMux* pm) noexcept { port_mux_ = pm; }

private:
    void update_interrupt_state() noexcept;
    void abort_transfer() noexcept;
    void service_slave_and_ss() noexcept;
    [[nodiscard]] bool is_buffer_mode() const noexcept { return (ctrlb_ & CTRLB_BUFEN) != 0U; }

    const Spi8xDescriptor desc_;
    class EventSystem* evsys_ {nullptr};
    class PortMux* port_mux_ {nullptr};
    std::array<AddressRange, 2> ranges_{};

    u8 ctrla_{0U};
    u8 ctrlb_{0U};
    u8 intctrl_{0U};
    u8 intflags_{0U};
    u8 data_{0U};

    bool transfer_in_progress_{false};
    u64 transfer_cycles_elapsed_{0};
    u64 transfer_duration_{32U}; // Default 8 bits @ /4

    u8 tx_buffer_{0U};
    u8 shift_register_{0U};
    u8 rx_byte_{0U};
    bool tx_buffer_full_{false};
    u8 rx_fifo_[2]{0U, 0U};
    u8 rx_fifo_count_{0U};
    bool intflags_read_since_if_{false};
    bool intflags_read_since_wrcol_{false};

    // Slave mode state
    bool slave_sck_last_{false};
    u8 slave_bits_{0U};
    u8 slave_rx_{0U};

    static constexpr u8 CTRLA_ENABLE = 0x01U;
    static constexpr u8 CTRLA_CLK2X  = 0x10U;
    static constexpr u8 CTRLA_MASTER = 0x20U;
    static constexpr u8 CTRLA_DORD   = 0x40U;

    static constexpr u8 CTRLB_BUFEN  = 0x80U;
    static constexpr u8 CTRLB_SSD    = 0x04U;
    static constexpr u8 CTRLB_MODE_MASK = 0x03U;

    // Normal mode INTCTRL / INTFLAGS
    static constexpr u8 INTCTRL_IE     = 0x01U;
    static constexpr u8 INTFLAGS_IF    = 0x80U;
    static constexpr u8 INTFLAGS_WRCOL = 0x40U;

    // Buffer mode INTCTRL / INTFLAGS
    static constexpr u8 INTCTRL_RXCIE  = 0x80U;
    static constexpr u8 INTCTRL_TXCIE  = 0x40U;
    static constexpr u8 INTCTRL_DREIE  = 0x20U;
    static constexpr u8 INTCTRL_SSIE   = 0x10U;

    static constexpr u8 INTFLAGS_RXCIF  = 0x80U;
    static constexpr u8 INTFLAGS_TXCIF  = 0x40U;
    static constexpr u8 INTFLAGS_DREIF  = 0x20U;
    static constexpr u8 INTFLAGS_SSIF   = 0x10U;
    static constexpr u8 INTFLAGS_BUFOVF = 0x01U;
};

} // namespace vioavr::core
