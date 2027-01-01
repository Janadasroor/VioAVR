#include "vioavr/core/twi.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/pin_mux.hpp"
#include <algorithm>

namespace vioavr::core {

namespace {
// TWI Status Codes
constexpr u8 kStatusStart           = 0x08U;
constexpr u8 kStatusRepStart        = 0x10U;
constexpr u8 kStatusMasterTxAddrAck = 0x18U;
constexpr u8 kStatusMasterTxAddrNack= 0x20U;
constexpr u8 kStatusMasterTxDataAck = 0x28U;
constexpr u8 kStatusMasterTxDataNack= 0x30U;
constexpr u8 kStatusArbitrationLost = 0x38U;
constexpr u8 kStatusMasterRxAddrAck = 0x40U;
constexpr u8 kStatusMasterRxAddrNack= 0x48U;
constexpr u8 kStatusMasterRxDataAck = 0x50U;
constexpr u8 kStatusMasterRxDataNack= 0x58U;

constexpr u8 kStatusSlaveRxAddrAck  = 0x60U;
constexpr u8 kStatusSlaveRxArbLostAck = 0x68U;
constexpr u8 kStatusSlaveRxGenAck   = 0x70U;
constexpr u8 kStatusSlaveRxGenArbLostAck = 0x78U;
constexpr u8 kStatusSlaveRxDataAck  = 0x80U;
constexpr u8 kStatusSlaveRxDataNack = 0x88U;
constexpr u8 kStatusSlaveRxGenDataAck = 0x90U;
constexpr u8 kStatusSlaveRxGenDataNack = 0x98U;
constexpr u8 kStatusSlaveStop       = 0xA0U;

constexpr u8 kStatusSlaveTxAddrAck  = 0xA8U;
constexpr u8 kStatusSlaveTxArbLostAck = 0xB0U;
constexpr u8 kStatusSlaveTxDataAck  = 0xB8U;
constexpr u8 kStatusSlaveTxDataNack = 0xC0U;
constexpr u8 kStatusSlaveTxLastDataAck = 0xC8U;

constexpr u8 kStatusNoInfo          = 0xF8U;
constexpr u8 kStatusBusError       = 0x00U;
}

Twi::Twi(std::string_view name, const TwiDescriptor& descriptor, PinMux* pin_mux) noexcept
    : name_(name), desc_(descriptor), pin_mux_(pin_mux)
{
    const std::array<u16, 6> addrs = {
        desc_.twbr_address, desc_.twsr_address, desc_.twar_address,
        desc_.twdr_address, desc_.twcr_address, desc_.twamr_address
    };
    std::vector<u16> sorted;
    sorted.reserve(addrs.size());
    for (u16 a : addrs) {
        if (a != 0U) sorted.push_back(a);
    }
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    for (u16 a : sorted) {
        if (!ranges_.empty() && a == ranges_.back().end + 1U) {
            ranges_.back().end = a;
        } else {
            ranges_.push_back(AddressRange{a, a});
        }
    }
}

std::string_view Twi::name() const noexcept { return name_; }
std::span<const AddressRange> Twi::mapped_ranges() const noexcept { return ranges_; }

void Twi::reset() noexcept
{
    twbr_ = 0;
    twsr_ = 0xF8U;
    twar_ = 0;
    twdr_ = 0xFFU;
    twcr_ = 0;
    twamr_ = 0;
    release_scl();
    mode_ = Mode::idle;
    step_cycles_left_ = 0;
    interrupt_pending_ = false;
    sla_matched_ = false;
    general_call_matched_ = false;
    sla_acked_ = true;
    master_target_self_ = false;
    holding_scl_ = false;
    rx_idx_ = 0;
    rx_buffer_.clear();
    tx_buffer_.clear();
    update_interrupt_state();
}

void Twi::tick(const u64 elapsed_cycles) noexcept
{
    if (step_cycles_left_ == 0U) return;
    if (power_reduction_enabled()) return;

    {
        // Clock stretching: while a slave holds SCL low, the master's bit
        // clock freezes (the countdown resumes after the slave releases).
        // Only master-role steps consult the pin; slave steps are self-timed.
        // A unit never holds while counting (hold starts at step completion),
        // so any observed hold is necessarily another unit: no self-deadlock.
        if ((mode_ == Mode::master_tx || mode_ == Mode::master_rx) && scl_held_by_other()) {
            return;
        }
        if (elapsed_cycles >= step_cycles_left_) {
            step_cycles_left_ = 0;
            complete_step();
        } else {
            step_cycles_left_ -= static_cast<u32>(elapsed_cycles);
        }
    }
}

u8 Twi::read(const u16 address) noexcept
{
    if (address == desc_.twbr_address) return twbr_;
    if (address == desc_.twsr_address) return twsr_;
    if (address == desc_.twar_address) return twar_;
    if (address == desc_.twdr_address) return twdr_;
    if (address == desc_.twcr_address) {
        u8 val = twcr_;
        if (interrupt_pending_) val |= desc_.twint_mask;
        return val;
    }
    if (address == desc_.twamr_address) return twamr_;
    return 0U;
}

void Twi::write(const u16 address, const u8 value) noexcept
{
    if (address == desc_.twbr_address) twbr_ = value;
    else if (address == desc_.twsr_address) twsr_ = (twsr_ & 0xF8U) | (value & 0x03U);
    else if (address == desc_.twar_address) twar_ = value;
    else if (address == desc_.twdr_address) {
        if ((twcr_ & desc_.twen_mask) != 0U && !interrupt_pending_) {
            twcr_ |= 0x08U; // TWWC
        } else {
            twdr_ = value;
            twcr_ &= static_cast<u8>(~0x08U); // Clear TWWC when TWINT is high
        }
    }
    else if (address == desc_.twcr_address) {
        // PinMux claims are per-owner, not per-instance: only a unit in a
        // slave role may release the shared TWI stretch hold (a master never
        // holds, so its TWCR writes must not drop another unit's hold).
        // Known limit: with several slaves stretching at once, the first
        // one serviced releases the shared hold (errs toward progress).
        const bool may_release =
            (mode_ != Mode::master_tx && mode_ != Mode::master_rx);
        // TWINT is cleared by writing 1
        if (value & desc_.twint_mask) {
            interrupt_pending_ = false;
            twcr_ &= static_cast<u8>(~0x08U); // clear TWWC
            if (may_release) release_scl(); // Firmware resumes: stretch over.

            // Trigger next step if TWEN is set
            if (value & desc_.twen_mask) {
                // Calculate bit rate timing
                // F_SCL = CPU_CLK / (16 + 2*TWBR * 4^Prescaler)
                u32 prescaler = 1 << (2 * (twsr_ & 0x03U));
                u32 divisor = 16 + 2 * twbr_ * prescaler;
                step_cycles_left_ = divisor * 9U; // One byte + ACK = 9 bit-times
            }
        }
        // TWEN 1->0 takes the unit off the bus: release any stretch hold.
        if (may_release && (twcr_ & desc_.twen_mask) != 0U && (value & desc_.twen_mask) == 0U) {
            release_scl();
        }
        const u8 keep_twwc = (value & desc_.twint_mask) ? 0U : (twcr_ & 0x08U);
        twcr_ = static_cast<u8>((value & ~(desc_.twint_mask | 0x08U)) | keep_twwc); // Clear TWINT internally
    }
    else if (address == desc_.twamr_address) twamr_ = value;
    update_interrupt_state();
}

bool Twi::pending_interrupt_request(InterruptRequest& request) const noexcept
{
    if (interrupt_pending_ && (twcr_ & desc_.twie_mask)) {
        request = {desc_.vector_index, 0U};
        return true;
    }
    return false;
}

bool Twi::consume_interrupt_request(InterruptRequest& request) noexcept
{
    if (pending_interrupt_request(request)) return true;
    return false;
}

void Twi::complete_step() noexcept
{
    // The state transition happens when TWINT is cleared.
    // Based on the current mode and bits in TWCR (STA, STO, EA).
    
    if (twcr_ & desc_.twsta_mask) {
        // Master: Send START. A new transfer invalidates any old slave match.
        // Becoming master also drops any stale slave stretch hold.
        release_scl();
        sla_matched_ = false;
        general_call_matched_ = false;
        const Mode prev_mode = mode_;
        mode_ = Mode::master_tx;
        set_status((prev_mode == Mode::idle) ? kStatusStart : kStatusRepStart);
        twcr_ &= ~desc_.twsta_mask; // STA is not automatically cleared in hardware until next action? 
        // Actually, STA remains set until SLA+W/R is sent if I recall. 
        // But for simulation, we'll clear it after the start condition is recorded.
    } else if (twcr_ & desc_.twsto_mask) {
        // Master: Send STOP. The bus goes idle: release any stretch hold.
        release_scl();
        mode_ = Mode::idle;
        master_target_self_ = false;
        sla_matched_ = false;
        general_call_matched_ = false;
        set_status(kStatusNoInfo);
        twcr_ &= ~desc_.twsto_mask;
        if (bus_) bus_->twi_stop_broadcast();
        update_interrupt_state();
        return; // TWI-01: TWSTO does NOT set TWINT.
    } else {
        // Normal data/addr transfer
        switch (mode_) {
            case Mode::master_tx:
                handle_master_step();
                break;
            case Mode::master_rx:
                handle_master_step();
                break;
            case Mode::slave_rx:
            case Mode::slave_tx:
                handle_slave_step();
                break;
            case Mode::idle:
                // Check if we were addressed as slave (Passive monitoring)
                // This is a simplification for simulation.
                break;
        }
    }
    
    interrupt_pending_ = true;
    // Clock stretching is inherent: SCL is held low while interrupt_pending_ is set.
    // The master cannot proceed until the CPU clears TWINT, which releases SCL.
    update_interrupt_state();
}

void Twi::handle_master_step() noexcept
{
    const u8 status = twsr_ & 0xF8U;
    if (status == kStatusStart || status == kStatusRepStart) {
        // SLA+W/R just sent
        const bool is_read = (twdr_ & 0x01U);
        // Loopback: this instance's own address (single-device self test).
        master_target_self_ = check_twi_address(twdr_);
        const bool acked = (bus_ && bus_->twi_broadcast(twdr_));
        
        if (is_read) {
            mode_ = Mode::master_rx;
            set_status(acked ? kStatusMasterRxAddrAck : kStatusMasterRxAddrNack);
        } else {
            mode_ = Mode::master_tx;
            set_status(acked ? kStatusMasterTxAddrAck : kStatusMasterTxAddrNack);
        }
    } else if (mode_ == Mode::master_tx) {
        // Data byte just sent — check for slave ACK.
        // Self-loopback (master addresses its own TWAR): ACK via TWEA.
        bool acked = (bus_ && bus_->twi_data_send(twdr_));
        if (!acked && master_target_self_) {
            acked = (twcr_ & desc_.twea_mask) != 0U;
        }
        set_status(acked ? kStatusMasterTxDataAck : kStatusMasterTxDataNack);
        if (acked) tx_buffer_.push_back(twdr_);
    } else if (mode_ == Mode::master_rx) {
        // Data byte just received
        if (rx_idx_ < rx_buffer_.size()) {
            twdr_ = rx_buffer_[rx_idx_++];
            set_status((twcr_ & desc_.twea_mask) ? kStatusMasterRxDataAck : kStatusMasterRxDataNack);
        } else {
            set_status(kStatusMasterRxDataNack);
        }
    }
}

void Twi::on_twi_match(u8 address) noexcept
{
    sla_acked_ = (twcr_ & desc_.twea_mask) != 0U;
    if (mode_ == Mode::master_tx || mode_ == Mode::master_rx) {
        return;
    }
    // TWI-04: when TWEA=0, slave does not ACK and does not enter addressed state.
    if (!sla_acked_) {
        sla_matched_ = false;
        general_call_matched_ = false;
        return;
    }
    if (address & 0x01U) {
        mode_ = Mode::slave_tx;
        set_status(kStatusSlaveTxAddrAck);
    } else {
        mode_ = Mode::slave_rx;
        if (address == 0U) {
            set_status(kStatusSlaveRxGenAck);
        } else {
            set_status(kStatusSlaveRxAddrAck);
        }
    }
    sla_matched_ = true;
    general_call_matched_ = (address == 0U);
    interrupt_pending_ = true;
    hold_scl(); // Addressed slave stretches SCL until TWINT is cleared.
    update_interrupt_state();
}

void Twi::on_twi_stop() noexcept
{
    // Datasheet Table 26-5: STOP received while addressed slave -> 0xA0.
    // Master instances are already idle here (complete_step ran first).
    // The bus is free after STOP: no stretch hold despite TWINT pending.
    if (mode_ == Mode::slave_rx || mode_ == Mode::slave_tx) {
        release_scl();
        mode_ = Mode::idle;
        set_status(kStatusSlaveStop);
        sla_matched_ = false;
        general_call_matched_ = false;
        master_target_self_ = false;
        interrupt_pending_ = true;
        update_interrupt_state();
    }
}

void Twi::force_arbitration_lost() noexcept
{
    mode_ = Mode::idle;
    set_status(kStatusArbitrationLost);
    interrupt_pending_ = true;
    hold_scl(); // Unit drops to slave role and stretches until TWINT clears.
    update_interrupt_state();
}

void Twi::force_bus_error() noexcept
{
    mode_ = Mode::idle;
    set_status(kStatusBusError);
    interrupt_pending_ = true;
    update_interrupt_state();
}

void Twi::handle_slave_step() noexcept
{
    const bool twea = (twcr_ & desc_.twea_mask) != 0U;
    if (mode_ == Mode::slave_rx) {
        if (twea) tx_buffer_.push_back(twdr_);
        if (general_call_matched_) {
            set_status(twea ? kStatusSlaveRxGenDataAck : kStatusSlaveRxGenDataNack);
        } else {
            set_status(twea ? kStatusSlaveRxDataAck : kStatusSlaveRxDataNack);
        }
    } else if (mode_ == Mode::slave_tx) {
        if (rx_idx_ < rx_buffer_.size()) {
            twdr_ = rx_buffer_[rx_idx_++];
            set_status(twea ? kStatusSlaveTxDataAck : kStatusSlaveTxLastDataAck);
        } else {
            set_status(kStatusSlaveTxDataNack);
        }
    }
}

bool Twi::on_twi_data(u8 data) noexcept
{
    if (!sla_matched_ && !general_call_matched_) return false;

    // Note: mode_ may be master_tx/rx here because handle_master_step()
    // overwrites the mode after on_twi_match sets it to slave_rx.
    // Use sla_matched_ instead of mode_ to determine if we're the active slave.
    twdr_ = data;
    const bool twea = (twcr_ & desc_.twea_mask) != 0U;
    if (twea) {
        tx_buffer_.push_back(data);
    }
    if (general_call_matched_) {
        set_status(twea ? kStatusSlaveRxGenDataAck : kStatusSlaveRxGenDataNack);
    } else {
        set_status(twea ? kStatusSlaveRxDataAck : kStatusSlaveRxDataNack);
    }
    interrupt_pending_ = true;
    hold_scl(); // Slave stretches after each ACKed byte until TWINT clears.
    update_interrupt_state();
    return twea;
}

bool Twi::check_twi_address(u8 address) const noexcept
{
    const u8 target = static_cast<u8>(address >> 1U);
    // TWI-03: General Call (7-bit address 0) must be checked first.
    if (target == 0U) {
        return (address == 0U) && ((twar_ & 0x01U) != 0U);
    }

    const u8 my_addr = static_cast<u8>(twar_ >> 1U);
    const u8 mask = static_cast<u8>(twamr_ >> 1U);
    // bits set in TWAMR mask out comparison
    return (target & ~mask) == (my_addr & ~mask);
}

void Twi::set_rx_buffer(const std::vector<u8>& data) noexcept
{
    rx_buffer_ = data;
    rx_idx_ = 0;
}

const std::vector<u8>& Twi::tx_buffer() const noexcept { return tx_buffer_; }
bool Twi::busy() const noexcept { return step_cycles_left_ > 0; }
bool Twi::power_reduction_enabled() const noexcept
{
    if (!bus_ || desc_.pr_address == 0U || desc_.pr_bit == 0xFFU) {
        return false;
    }
    return (bus_->read_data(desc_.pr_address) & (1U << desc_.pr_bit)) != 0;
}

void Twi::update_interrupt_state() noexcept
{
    set_interrupt_pending(interrupt_pending_ && (twcr_ & desc_.twie_mask));
}

bool Twi::pins_mapped() const noexcept
{
    return pin_mux_ != nullptr && desc_.scl_pin_address != 0U;
}

void Twi::hold_scl() noexcept
{
    if (!pins_mapped()) return;
    holding_scl_ = true;
    // Open-drain hold: claim the pin and drive low (wired-AND with the
    // master's clock and any other stretcher). Released on TWINT clear.
    pin_mux_->claim_pin_by_address(desc_.scl_pin_address, desc_.scl_pin_bit, PinOwner::twi);
    pin_mux_->update_pin_by_address(desc_.scl_pin_address, desc_.scl_pin_bit,
                                    PinOwner::twi, true, false, false, true);
}

void Twi::release_scl() noexcept
{
    if (!pins_mapped()) return;
    holding_scl_ = false;
    pin_mux_->release_pin_by_address(desc_.scl_pin_address, desc_.scl_pin_bit, PinOwner::twi);
}

bool Twi::scl_held_by_other() noexcept
{
    if (!pins_mapped()) return false;
    if (holding_scl_) return false; // Self-loopback: never deadlock on our own hold.
    const PinState state =
        pin_mux_->get_state_by_address(desc_.scl_pin_address, desc_.scl_pin_bit);
    return state.owner == PinOwner::twi && !state.drive_level;
}

} // namespace vioavr::core
