#pragma once

#include "vioavr/core/device.hpp"
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include <array>
#include <string>
#include <deque>

namespace vioavr::core {

class Uart8x final : public IoPeripheral, public IRoutingObserver {
public:
    explicit Uart8x(const Uart8xDescriptor& descriptor, PinMux& pin_mux) noexcept;

    [[nodiscard]] std::string_view name() const noexcept override { return "UART8X"; }
    [[nodiscard]] const Uart8xDescriptor& descriptor() const noexcept { return desc_; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;

    void reset() noexcept override;
    void tick(u64 elapsed_cycles) noexcept override;
    [[nodiscard]] u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;
    [[nodiscard]] bool pending_interrupt_request(InterruptRequest& request) const noexcept override;
    [[nodiscard]] bool consume_interrupt_request(InterruptRequest& request) noexcept override;
    [[nodiscard]] bool supports_interrupt_mask() const noexcept override { return true; }

    void on_routing_changed() noexcept override;

    void set_memory_bus(class MemoryBus* bus) noexcept override { bus_ = bus; }
    void set_event_system(class EventSystem* evsys) noexcept override;
    void set_port_mux(class PortMux* pm) noexcept { port_mux_ = pm; }

    // Stream interface. frame_error = bad stop bit (FERR); parity_error =
    // wrong parity bit (PERR, only when CTRLC PMODE enables parity).
    // Flags travel in RXDATAH with the received byte.
    void inject_received_byte(u8 data, bool bit9 = false, bool frame_error = false,
                              bool parity_error = false) noexcept;
    [[nodiscard]] bool has_tx_byte() const noexcept { return !tx_output_queue_.empty(); }
    bool consume_transmitted_byte(u16& data) noexcept;

private:
    Uart8xDescriptor desc_;
    PinMux* pin_mux_;
    class PortMux* port_mux_ {nullptr};
    class MemoryBus* bus_ {nullptr};
    class EventSystem* evsys_ {nullptr};
    std::array<AddressRange, 8> ranges_;
    bool xmega_mode_ {false};

    u8 ctrla_ {};
    u8 ctrlb_ {};
    u8 ctrlc_ {};
    u8 ctrld_ {};
    u16 baud_ {};
    u8 status_ {};
    u8 dbgctrl_ {};
    u8 evctrl_ {};
    
    u8 tx_data_buffer_ {};
    u8 txdatah_ {};
    bool tx_data_busy_ {};

    struct FifoEntry {
        u8 data;
        u8 high;
    };
    FifoEntry rx_fifo_[2] {};
    u8 rx_fifo_write_idx_ {0};
    u8 rx_fifo_read_idx_ {0};
    u8 rx_fifo_count_ {0};

    // Bit-level simulation state
    bool tx_in_progress_ {};
    u16 tx_shift_reg_ {};
    u8 tx_bits_left_ {};
    u8 tx_total_bits_ {};
    double tx_bit_duration_ {};
    double tx_cycle_accumulator_ {};

    bool rx_in_progress_ = false;
    bool rx_is_injected_ = false;
    bool rx_injected_ferr_ = false;
    bool rx_injected_perr_ = false;
    u8 rx_injected_data_ = 0;
    u16 rx_shift_reg_ {};
    u8 rx_bits_left_ {};
    u8 rx_total_bits_ {};
    u8 rx_char_size_ {};
    double rx_bit_duration_ {};
    double rx_cycle_accumulator_ {};

    static constexpr u8 STATUS_RXCIF = 0x80;
    static constexpr u8 STATUS_TXCIF = 0x40;
    static constexpr u8 STATUS_DREIF = 0x20;
    static constexpr u8 STATUS_RXSIF = 0x10;
    static constexpr u8 STATUS_IS_BUSY = 0x01;

    static constexpr u8 CTRLB_RXEN = 0x80;
    static constexpr u8 CTRLB_TXEN = 0x40;
    static constexpr u8 CTRLB_LBME = 0x08;
    static constexpr u8 CTRLB_RXMODE_MASK = 0x06;
    static constexpr u8 CTRLB_MPCM = 0x01;

    static constexpr u8 CTRLA_RXCIE = 0x80;
    static constexpr u8 CTRLA_TXCIE = 0x40;
    static constexpr u8 CTRLA_DREIE = 0x20;
    static constexpr u8 CTRLA_LBME = 0x08; // CTRLA.LBME is bit 3 (0x08); 0x01 is RS485[0]

    static constexpr u8 CTRLC_PMODE_MASK = 0x30;
    static constexpr u8 CTRLC_SBMODE = 0x08;
    static constexpr u8 RXDATAH_RXCIF = 0x80;
    static constexpr u8 RXDATAH_BUFOVF = 0x40;
    static constexpr u8 RXDATAH_FERR = 0x04;
    static constexpr u8 RXDATAH_PERR = 0x02;
    static constexpr u8 RXDATAH_DATA8 = 0x01;

    [[nodiscard]] static bool is_xmega_layout(const Uart8xDescriptor& desc) noexcept {
        return desc.rxdata_address != 0 && desc.ctrla_address != 0
            && desc.rxdata_address == desc.txdata_address
            && desc.rxdata_address < desc.ctrla_address;
    }

    [[nodiscard]] double compute_bit_duration(bool for_rx) const noexcept;
    [[nodiscard]] u8 char_size() const noexcept;
    void update_pin_ownership() noexcept;
    void actually_push_to_fifo(u8 data, bool bit9, bool frame_error = false,
                               bool parity_error = false) noexcept;
    void update_interrupt_state() noexcept;
    void drive_tx_pin(PinLevel level, bool claim = true) noexcept;
    
    u8 rx_latched_high_ {};
    PinLevel rx_last_level_ {PinLevel::high};
    std::deque<u16> tx_output_queue_;
    bool tx_event_triggered_ {false};
};

} // namespace vioavr::core
 
