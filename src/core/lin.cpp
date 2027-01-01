#include "vioavr/core/lin.hpp"
#include "vioavr/core/memory_bus.hpp"
#include <algorithm>

namespace vioavr::core {

LinUART::LinUART(const LinDescriptor& desc) noexcept : desc_(desc) {
    if (desc_.ctrla_address != 0) {
        const u16 span = desc_.atmega_m1_layout ? 10U : 7U;
        ranges_[0] = {desc_.ctrla_address, static_cast<u16>(desc_.ctrla_address + span)};
    }
}

std::span<const AddressRange> LinUART::mapped_ranges() const noexcept {
    return {ranges_.data(), desc_.ctrla_address != 0 ? 1U : 0U};
}

void LinUART::reset() noexcept {
    lincr_ = 0;
    linsir_ = 0;
    linenir_ = 0;
    linerr_ = 0;
    linbtr_ = 0x20U;
    linbrr_ = 0;
    linbrrh_ = 0;
    lindlr_ = 0;
    linidr_ = 0;
    linsel_ = 0;
    lindat_ = 0;
    state_ = State::Idle;
    fifo_.clear();
    fifo_idx_ = 0;
    checksum_ = 0;
    bit_timer_ = 0;
    tx_bit_pos_ = 0;
    tx_shift_reg_ = 0;
    tx_active_ = false;
    rx_shift_reg_ = 0;
    rx_bits_left_ = 0;
    rx_active_ = false;
    rx_current_byte_ = 0;
    rx_data_valid_ = false;
    int_pending_ = false;
    if (tx_pin_address_ && pin_mux_)
        pin_mux_->release_pin_by_address(tx_pin_address_, tx_pin_bit_, PinOwner::uart);
}

void LinUART::tick(u64 elapsed_cycles) noexcept {
    if (power_reduction_enabled()) return;
    u64 lbt = linbtr_ & 0x3FU;
    if (lbt == 0U) lbt = 32U;
    const u16 brr = desc_.atmega_m1_layout
        ? static_cast<u16>((static_cast<u16>(linbrrh_ & 0x0FU) << 8U) | linbrr_)
        : static_cast<u16>(linbrr_);
    u64 bit_duration = lbt * (static_cast<u64>(brr) + 1ULL);
    if (bit_duration < 8) bit_duration = 8;

    if (tx_active_) {
        bit_timer_ += elapsed_cycles;
        if (bit_timer_ >= bit_duration) {
            bit_timer_ -= bit_duration;
            bool bit_val = (tx_shift_reg_ >> tx_bit_pos_) & 1U;
            if (tx_bit_pos_ == 0) {
                bit_val = false;
            } else if (tx_bit_pos_ == 9) {
                bit_val = true;
            }
            if (tx_pin_address_ && pin_mux_)
                pin_mux_->update_pin_by_address(tx_pin_address_, tx_pin_bit_,
                    PinOwner::uart, true, bit_val);
            tx_bit_pos_++;
            if (tx_bit_pos_ >= 10) {
                tx_active_ = false;
                if (fifo_idx_ < fifo_.size()) {
                    ++fifo_idx_;
                }
                if (fifo_idx_ >= fifo_.size() &&
                    (state_ == State::Checksum || fifo_idx_ >= expected_data_len_)) {
                    fifo_.clear();
                    fifo_idx_ = 0;
                    state_ = State::Idle;
                    linsir_ &= ~desc_.linsir_lbusy_mask;
                    linsir_ |= desc_.linsir_ltxok_mask;
                    update_interrupt_pending();
                }
            }
        }
    }

    if (!(lincr_ & desc_.lincr_lena_mask)) return;
    u8 lcmd = lincr_ & desc_.lincr_lcmd_mask;
    if (lcmd == 0x01 && !tx_active_ && fifo_idx_ < fifo_.size()) {
        u8 byte = fifo_[fifo_idx_];
        tx_shift_reg_ = (0x0200U) | (static_cast<u16>(byte) << 1);
        tx_bit_pos_ = 0;
        tx_active_ = true;
        bit_timer_ = 0;
        linsir_ |= desc_.linsir_lbusy_mask;
    }
}

u8 LinUART::read(u16 address) noexcept {
    u16 offset = address - desc_.ctrla_address;
    if (desc_.atmega_m1_layout) {
        switch (offset) {
            case 0: return lincr_;
            case 1: return linsir_;
            case 2: return linenir_;
            case 3: return linerr_;
            case 4: return linbtr_;
            case 5: return linbrr_;
            case 6: return linbrrh_;
            case 7: return lindlr_;
            case 8: return linidr_;
            case 9: return linsel_;
            case 10: return lindat_;
            default: return 0;
        }
    }
    switch (offset) {
        case 0: return lincr_;
        case 1: return linsir_;
        case 2: return linenir_;
        case 3: return linerr_;
        case 4: return linbtr_;
        case 5: return linbrr_;
        case 6: return linidr_;
        case 7: return lindat_;
        default: return 0;
    }
}

void LinUART::write(u16 address, u8 value) noexcept {
    u16 offset = address - desc_.ctrla_address;
    if (desc_.atmega_m1_layout) {
        switch (offset) {
            case 6: linbrrh_ = value; return;
            case 7: lindlr_ = value; return;
            case 8: offset = 6; break; // LINIDR
            case 9: linsel_ = value; return;
            case 10: offset = 7; break; // LINDAT
            default: break;
        }
    }
    switch (offset) {
        case 0: {
            lincr_ = value;
            if (lincr_ & desc_.lincr_lswres_mask) {
                reset();
                lincr_ &= ~desc_.lincr_lswres_mask;
            }
            u8 lcmd = lincr_ & desc_.lincr_lcmd_mask;
            if (lcmd == 0x01) {
                state_ = State::SyncBreak;
                linsir_ |= desc_.linsir_lbusy_mask;
                fifo_.clear();
                fifo_idx_ = 0;
                checksum_ = 0U;
                expected_data_len_ = get_frame_length();
            } else if (lcmd == 0x02) {
                state_ = State::SyncBreak;
                linsir_ |= desc_.linsir_lbusy_mask;
                fifo_.clear();
                fifo_idx_ = 0;
                checksum_ = 0U;
                expected_data_len_ = get_frame_length();
            }
            break;
        }
        case 1: {
            const u8 clear_mask = value & (desc_.linsir_lerr_mask | desc_.linsir_lidok_mask |
                                           desc_.linsir_ltxok_mask | desc_.linsir_lrxok_mask);
            linsir_ &= static_cast<u8>(~clear_mask);
            if (clear_mask & desc_.linsir_lerr_mask) {
                linerr_ = 0U;
            }
            update_interrupt_pending();
            break;
        }
        case 2:
            linenir_ = value;
            update_interrupt_pending();
            break;
        case 3:
            // LINERR is read-only; cleared when LINSIR.LERR is W1C-cleared.
            break;
        case 4:
            linbtr_ = value;
            break;
        case 5:
            linbrr_ = value;
            break;
        case 6: {
            linidr_ = value;
            linsir_ &= ~desc_.linsir_lidst_mask;
            linsir_ |= static_cast<u8>(((value & 0x3FU) << 4) & desc_.linsir_lidst_mask);
            break;
        }
        case 7: {
            lindat_ = value;
            if (state_ == State::Data || state_ == State::SyncBreak) {
                if (state_ == State::SyncBreak) {
                    state_ = State::Data;
                }
                fifo_.push_back(value);
                calculate_checksum(value);
                if (fifo_.size() >= expected_data_len_) {
                    state_ = State::Checksum;
                }
            } else if (state_ == State::Idle) {
                fifo_.push_back(value);
            }
            break;
        }
    }
}

void LinUART::update_interrupt_pending() noexcept {
    if ((linsir_ & 0x0FU) & (linenir_ & 0x0FU)) {
        int_pending_ = true;
    } else {
        int_pending_ = false;
    }
}

bool LinUART::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if (int_pending_ && desc_.vector_index != 0xFF) {
        request.vector_index = desc_.vector_index;
        return true;
    }
    return false;
}

bool LinUART::consume_interrupt_request(InterruptRequest& request) noexcept {
    if (int_pending_ && desc_.vector_index != 0xFF) {
        request.vector_index = desc_.vector_index;
        // LINSIR flags are W1C; do not auto-clear int_pending_ on vector entry.
        return true;
    }
    return false;
}

void LinUART::simulate_rx_break() noexcept {
    if (state_ == State::SyncBreak || state_ == State::Idle) {
        state_ = State::SyncField;
    }
}

void LinUART::simulate_rx_byte(u8 data) noexcept {
    switch (state_) {
        case State::SyncField:
            if (data == 0x55) state_ = State::Identifier;
            else { linerr_ |= 0x01; linsir_ |= desc_.linsir_lerr_mask; state_ = State::Idle; }
            break;
        case State::Identifier:
            linidr_ = data;
            linsir_ |= desc_.linsir_lidok_mask;
            expected_data_len_ = get_frame_length();
            state_ = State::Data;
            fifo_.clear();
            fifo_idx_ = 0;
            checksum_ = 0;
            // LIN 2.x enhanced checksum seeds with protected ID (PID) when LIN13==0 and ID < 0x3C.
            if ((lincr_ & desc_.lincr_lin13_mask) == 0U && (linidr_ & 0x3FU) < 0x3CU) {
                calculate_checksum(linidr_);
            }
            break;
        case State::Data:
            fifo_.push_back(data);
            calculate_checksum(data);
            lindat_ = data;
            if (fifo_.size() >= expected_data_len_) {
                state_ = State::Checksum;
            }
            break;
        case State::Checksum:
            if (data == ((0xFFU - checksum_) & 0xFFU)) {
                linsir_ |= desc_.linsir_lrxok_mask;
            } else {
                linerr_ |= 0x08;
                linsir_ |= desc_.linsir_lerr_mask;
            }
            state_ = State::Idle;
            linsir_ &= ~desc_.linsir_lbusy_mask;
            break;
        default:
            break;
    }
    update_interrupt_pending();
}

std::vector<u8> LinUART::get_tx_data() const noexcept {
    return fifo_;
}

void LinUART::calculate_checksum(u8 data) noexcept {
    u16 sum = checksum_ + data;
    if (sum > 255) sum = (sum & 0xFFU) + 1;
    checksum_ = static_cast<u8>(sum);
}

u8 LinUART::get_frame_length() const noexcept {
    if (desc_.atmega_m1_layout && lindlr_ != 0U) {
        const u8 lcmd = lincr_ & desc_.lincr_lcmd_mask;
        const u8 len = (lcmd == 0x01U)
            ? static_cast<u8>((lindlr_ >> 4U) & 0x0FU)
            : static_cast<u8>(lindlr_ & 0x0FU);
        if (len != 0U) {
            return (len > 8U) ? 8U : len;
        }
    }
    u8 conf = (lincr_ & desc_.lincr_lconf_mask) >> 4;
    switch (conf) {
        case 0: return 2;
        case 1: return 4;
        case 2: return 8;
        case 3: {
            u8 id = linidr_ & 0x3FU;
            if (id <= 31) return 2;
            if (id <= 47) return 4;
            return 8;
        }
        default: return 0;
    }
}

void LinUART::evaluate_interrupts() noexcept {
    update_interrupt_pending();
}

bool LinUART::power_reduction_enabled() const noexcept {
    if (!bus_ || desc_.pr_address == 0U || desc_.pr_bit == 0xFFU) return false;
    return (bus_->read_data(desc_.pr_address) & (1U << desc_.pr_bit)) != 0;
}

} // namespace vioavr::core
