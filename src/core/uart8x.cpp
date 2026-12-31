#include "vioavr/core/uart8x.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/logger.hpp"
#include <algorithm>
#include <vector>
#include "vioavr/core/evsys.hpp"

namespace vioavr::core {

Uart8x::Uart8x(const Uart8xDescriptor& descriptor, PinMux& pin_mux) noexcept
    : desc_(descriptor), pin_mux_(&pin_mux), xmega_mode_(is_xmega_layout(descriptor))
{
    const std::array<u16, 10> addrs = {
        desc_.ctrla_address, desc_.ctrlb_address, desc_.ctrlc_address,
        desc_.ctrld_address, desc_.status_address, desc_.baud_address,
        desc_.rxdata_address, desc_.txdata_address, desc_.dbgctrl_address,
        desc_.evctrl_address
    };
    
    std::vector<u16> sorted;
    for (auto a : addrs) {
        if (a != 0) {
            sorted.push_back(a);
            if (a == desc_.baud_address || a == desc_.rxdata_address || a == desc_.txdata_address) {
                sorted.push_back(a + 1);
            }
        }
    }
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());

    size_t ri = 0;
    ranges_.fill({0, 0});
    for (size_t i = 0; i < sorted.size(); ++i) {
        if (ri > 0 && sorted[i] == ranges_[ri-1].end + 1) {
            ranges_[ri-1].end = sorted[i];
        } else {
            ranges_[ri++] = AddressRange{sorted[i], sorted[i]};
        }
    }
}

std::span<const AddressRange> Uart8x::mapped_ranges() const noexcept {
    size_t count = 0;
    while (count < ranges_.size() && ranges_[count].begin != 0) count++;
    return {ranges_.data(), count};
}

void Uart8x::reset() noexcept {
    ctrla_ = 0x00U;
    ctrlb_ = 0x00U;
    ctrlc_ = 0x03U; // 8N1
    ctrld_ = 0x00U;
    status_ = STATUS_DREIF;
    baud_ = 0U;
    dbgctrl_ = 0x00U;
    evctrl_ = 0x00U;
    tx_data_buffer_ = 0x00U;
    txdatah_ = 0x00U;
    rx_latched_high_ = 0x00U;
    rx_fifo_count_ = 0;
    rx_fifo_read_idx_ = 0;
    rx_fifo_write_idx_ = 0;
    tx_in_progress_ = false;
    tx_data_busy_ = false;
    tx_bits_left_ = 0;
    tx_total_bits_ = 0;
    tx_bit_duration_ = 0.0;
    tx_cycle_accumulator_ = 0.0;
    rx_in_progress_ = false;
    rx_is_injected_ = false;
    rx_injected_ferr_ = false;
    rx_injected_perr_ = false;
    rx_total_bits_ = 0;
    rx_bit_duration_ = 0.0;
    rx_cycle_accumulator_ = 0.0;
    rx_last_level_ = PinLevel::high;
    tx_output_queue_.clear();
    tx_event_triggered_ = false;
    update_interrupt_state();
}
    
void Uart8x::set_event_system(EventSystem* evsys) noexcept {
    evsys_ = evsys;
    if (evsys_ && desc_.user_event_address != 0) {
        u16 user_base = evsys_->users_base();
        if (desc_.user_event_address >= user_base) {
            u8 user_index = static_cast<u8>(desc_.user_event_address - user_base);
            evsys_->register_user_callback(user_index, [this](bool level) {
                if (level && (evctrl_ & 0x01) && (ctrlb_ & CTRLB_TXEN) && tx_data_busy_ && !tx_in_progress_) {
                    tx_event_triggered_ = true;
                }
            });
        }
    }
}

double Uart8x::compute_bit_duration(bool for_rx) const noexcept {
    if (xmega_mode_) {
        const double s = (ctrlb_ & 0x04U) ? 8.0 : 16.0;
        const u16 bsel = baud_ & 0x0FFFU;
        i8 bscale = static_cast<i8>((baud_ >> 12U) & 0x0FU);
        if (bscale >= 8) bscale -= 16;
        if (bscale >= 0) {
            const double scale = static_cast<double>(1U << bscale);
            return s * (static_cast<double>(bsel) + 1.0) * scale;
        }
        const double scale = 1.0 / static_cast<double>(1U << (-bscale));
        return s * (static_cast<double>(bsel) * scale + 1.0);
    }
    const u8 samples_per_bit = ((ctrlb_ & CTRLB_RXMODE_MASK) == 0x02U) ? 8U : 16U;
    if (baud_ > 0U) {
        return std::max(1.0, (static_cast<double>(baud_) * samples_per_bit) / 64.0);
    }
    return for_rx ? 16.0 : 16.0;
}

u8 Uart8x::char_size() const noexcept {
    const u8 chsize = ctrlc_ & 0x07U;
    if (chsize == 0x06U || chsize == 0x07U) return 9U;
    return static_cast<u8>(5U + (chsize & 0x03U));
}

void Uart8x::tick(u64 elapsed_cycles) noexcept {
    if (__builtin_expect(!tx_in_progress_ && !tx_data_busy_ && !rx_in_progress_ &&
                         (ctrlb_ & (CTRLB_TXEN | CTRLB_RXEN)) == 0U, 1)) {
        return;
    }

    const double tx_dur = compute_bit_duration(false);
    const u8 old_status = status_;

    for (u64 i = 0; i < elapsed_cycles; ++i) {
        // 1. Transmitter
        if (!tx_in_progress_ && tx_data_busy_) {
            bool can_start = !(evctrl_ & 0x01) || tx_event_triggered_;
            if (can_start) {
                tx_in_progress_ = true;
                tx_event_triggered_ = false;
                tx_data_busy_ = false;
                tx_cycle_accumulator_ = 0.0;
                tx_bit_duration_ = tx_dur;
                status_ |= STATUS_DREIF;
                
                // Construct frame
                const u8 data_bits = char_size();
                
                u16 data = (static_cast<u16>(txdatah_ & 0x01U) << 8U) | tx_data_buffer_;
                tx_shift_reg_ = data;
                
                u8 parity_bits = (ctrlc_ & CTRLC_PMODE_MASK) ? 1 : 0;
                u8 stop_bits = (ctrlc_ & CTRLC_SBMODE) ? 2 : 1;
                tx_total_bits_ = 1 + data_bits + parity_bits + stop_bits;
                tx_bits_left_ = tx_total_bits_;
            }
        }

        if (tx_in_progress_) {
            tx_cycle_accumulator_ += 1.0;

            // Physical pin driving for the current bit
            if (port_mux_) {
                u8 bit_idx = tx_total_bits_ - tx_bits_left_;
                PinLevel bit_level = PinLevel::high;
                
                if (bit_idx == 0) {
                    bit_level = PinLevel::low; // Start bit
                } else {
                    const u8 csize = char_size();
                    if (bit_idx <= csize) {
                        bit_level = (tx_shift_reg_ & (1 << (bit_idx - 1))) ? PinLevel::high : PinLevel::low;
                    } else {
                        // Parity or Stop bits
                        u8 pmode = (ctrlc_ & CTRLC_PMODE_MASK) >> 4;
                        if (pmode >= 2 && bit_idx == csize + 1) {
                            // Calculate parity of the data word
                            u16 data_val = tx_shift_reg_;
                            // Mask to csize bits
                            data_val &= (1 << csize) - 1;
                            
                            bool parity = false;
                            while (data_val) {
                                parity = !parity;
                                data_val &= (data_val - 1);
                            }
                            
                            if (pmode == 3) parity = !parity; // Odd parity
                            bit_level = parity ? PinLevel::high : PinLevel::low;
                        } else {
                            bit_level = PinLevel::high; // Stop bits
                        }
                    }
                }
                drive_tx_pin(bit_level);
            }

            if (tx_cycle_accumulator_ >= tx_bit_duration_) {
                tx_cycle_accumulator_ -= tx_bit_duration_;
                tx_bits_left_--;
                
                if (tx_bits_left_ == 0) {
                    tx_in_progress_ = false;
                    status_ |= STATUS_TXCIF;
                    tx_output_queue_.push_back(tx_shift_reg_);

                    drive_tx_pin(PinLevel::high); // Idle High
                    
                    // Loop-back handling (UART8X-08: require RXEN)
                    if ((ctrla_ & CTRLA_LBME) && (ctrlb_ & CTRLB_RXEN)) {
                        actually_push_to_fifo(static_cast<u8>(tx_shift_reg_), (tx_shift_reg_ >> 8) & 0x01);
                    }
                }
            }
        } else if (ctrlb_ & CTRLB_TXEN) {
            drive_tx_pin(PinLevel::high);
        }

        // 2. Receiver (bit-level simulation)
        if (!(ctrlb_ & CTRLB_RXEN)) {
            if (rx_in_progress_) {
                rx_in_progress_ = false;
                rx_is_injected_ = false;
                rx_injected_ferr_ = false;
                rx_injected_perr_ = false;
            }
        } else if ((ctrla_ & CTRLA_LBME) == 0U || rx_is_injected_) {
            const double rx_dur = compute_bit_duration(true);

            PinLevel rx_level = PinLevel::high;
            if (port_mux_) {
                rx_level = port_mux_->get_usart_rx_level(desc_.index);
            } else if (desc_.rxd_pin_address) {
                bool rx_level_bit = pin_mux_->get_state_by_address(desc_.rxd_pin_address, desc_.rxd_pin_bit).drive_level;
                rx_level = rx_level_bit ? PinLevel::high : PinLevel::low;
            }

            if (!rx_in_progress_) {
                if (rx_last_level_ == PinLevel::high && rx_level == PinLevel::low) {
                    rx_in_progress_ = true;
                    rx_cycle_accumulator_ = rx_dur / 2.0;
                    rx_char_size_ = char_size();
                    u8 rx_parity_bits = (ctrlc_ & CTRLC_PMODE_MASK) ? 1 : 0;
                    u8 rx_stop_bits = (ctrlc_ & CTRLC_SBMODE) ? 2 : 1;
                    rx_total_bits_ = 1 + rx_char_size_ + rx_parity_bits + rx_stop_bits;
                    rx_bits_left_ = rx_total_bits_;
                    rx_shift_reg_ = 0;
                    rx_injected_ferr_ = false;
                    rx_injected_perr_ = false;
                    status_ |= STATUS_RXSIF;
                }
            }
            rx_last_level_ = rx_level;

            if (rx_in_progress_) {
                rx_cycle_accumulator_ += 1.0;
                if (rx_cycle_accumulator_ + 0.5 >= rx_dur) {
                    rx_cycle_accumulator_ -= rx_dur;
                    rx_bits_left_--;
                    const u8 rx_parity_bits = (ctrlc_ & CTRLC_PMODE_MASK) ? 1U : 0U;
                    const u8 rx_stop_bits = (ctrlc_ & CTRLC_SBMODE) ? 2U : 1U;
                    if (rx_bits_left_ >= (rx_total_bits_ - rx_char_size_ - 1) && rx_bits_left_ <= (rx_total_bits_ - 2)) {
                        u8 bit_shift = static_cast<u8>((rx_total_bits_ - 2) - rx_bits_left_);
                        bool bit;
                        if (rx_is_injected_) {
                            bit = (rx_shift_reg_ >> bit_shift) & 1;
                        } else {
                            bit = (rx_level == PinLevel::high);
                        }
                        if (bit) {
                            rx_shift_reg_ |= (1 << bit_shift);
                        }
                    } else if (!rx_is_injected_ && rx_parity_bits != 0U && rx_bits_left_ == rx_stop_bits) {
                        u8 ones = 0U;
                        for (u8 b = 0; b < rx_char_size_; ++b) {
                            ones = static_cast<u8>(ones + ((rx_shift_reg_ >> b) & 1U));
                        }
                        const u8 pmode = (ctrlc_ & CTRLC_PMODE_MASK) >> 4;
                        const bool pbit = (rx_level == PinLevel::high);
                        const u8 total = static_cast<u8>(ones + (pbit ? 1U : 0U));
                        const bool wrong = (pmode == 2U) ? ((total % 2U) != 0U)
                                         : (pmode == 3U) ? ((total % 2U) == 0U)
                                         : false;
                        if (wrong) rx_injected_perr_ = true;
                    } else if (!rx_is_injected_ && rx_bits_left_ < rx_stop_bits) {
                        if (rx_level == PinLevel::low) rx_injected_ferr_ = true;
                    }
                    if (rx_bits_left_ == 0) {
                        bool bit9 = ((rx_shift_reg_ >> 8) & 0x01) != 0;
                        actually_push_to_fifo(static_cast<u8>(rx_shift_reg_ & 0xFF), bit9,
                                              rx_injected_ferr_, rx_injected_perr_);
                        rx_in_progress_ = false;
                        rx_is_injected_ = false;
                        rx_injected_ferr_ = false;
                        rx_injected_perr_ = false;
                    }
                }
            }
        }
    }

    if (status_ != old_status) {
        update_interrupt_state();
    }
}

u8 Uart8x::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.ctrlb_address) return ctrlb_;
    if (address == desc_.ctrlc_address) return ctrlc_;
    if (address == desc_.ctrld_address) return ctrld_;
    if (address == desc_.status_address) return status_;
    if (address == desc_.baud_address) return static_cast<u8>(baud_ & 0xFFU);
    if (address == desc_.baud_address + 1) return static_cast<u8>(baud_ >> 8U);
    if (address == desc_.rxdata_address) {
        if (rx_fifo_count_ == 0) return 0;
        u8 data = rx_fifo_[rx_fifo_read_idx_].data;
        rx_latched_high_ = rx_fifo_[rx_fifo_read_idx_].high;
        rx_fifo_read_idx_ = (rx_fifo_read_idx_ + 1) % 2;
        rx_fifo_count_--;
        if (rx_fifo_count_ == 0) status_ &= ~STATUS_RXCIF;
        update_interrupt_state();
        return data;
    }
    if (address == desc_.rxdata_address + 1) {
        u8 high = (rx_fifo_count_ > 0) ? rx_fifo_[rx_fifo_read_idx_].high : rx_latched_high_;
        if (status_ & STATUS_RXCIF) high |= RXDATAH_RXCIF;
        return high;
    }
    if (address == desc_.dbgctrl_address) return dbgctrl_;
    if (address == desc_.evctrl_address) return evctrl_;
    return 0U;
}

void Uart8x::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) ctrla_ = value;
    else if (address == desc_.ctrlb_address) {
        u8 old_ctrlb = ctrlb_;
        ctrlb_ = value;
        // Manage TX pin ownership
        if (!(value & CTRLB_TXEN)) {
            drive_tx_pin(PinLevel::high, false);
        } else if (!(old_ctrlb & CTRLB_TXEN)) {
            drive_tx_pin(PinLevel::high, true);
        }
    }
    else if (address == desc_.ctrlc_address) ctrlc_ = value;
    else if (address == desc_.ctrld_address) ctrld_ = value;
    else if (address == desc_.status_address) {
        if (value & STATUS_TXCIF) status_ &= ~STATUS_TXCIF;
        if (value & STATUS_RXSIF) status_ &= ~STATUS_RXSIF;
    }
    else if (address == desc_.baud_address) baud_ = (baud_ & 0xFF00U) | value;
    else if (address == desc_.baud_address + 1) baud_ = (baud_ & 0x00FFU) | (static_cast<u16>(value) << 8U);
    else if (address == desc_.txdata_address + 1) {
        txdatah_ = value;
    }
    else if (address == desc_.txdata_address) {
        if (ctrlb_ & CTRLB_TXEN) {
            tx_data_buffer_ = value;
            tx_data_busy_ = true;
            tx_event_triggered_ = false;
            status_ &= ~STATUS_DREIF;
        }
    }
    else if (address == desc_.dbgctrl_address) dbgctrl_ = value;
    else if (address == desc_.evctrl_address) evctrl_ = value;
    update_interrupt_state();
}

bool Uart8x::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if ((status_ & STATUS_RXCIF) && (ctrla_ & CTRLA_RXCIE)) {
        // printf("[DEBUG] Uart8x: Pending RXCIF interrupt\n");
        request = {desc_.rx_vector_index, 0U};
        return true;
    }
    if ((status_ & STATUS_DREIF) && (ctrla_ & CTRLA_DREIE)) {
        request = {desc_.dre_vector_index, 0U};
        return true;
    }
    if ((status_ & STATUS_TXCIF) && (ctrla_ & CTRLA_TXCIE)) {
        request = {desc_.tx_vector_index, 0U};
        return true;
    }
    return false;
}

bool Uart8x::consume_interrupt_request(InterruptRequest& request) noexcept {
    if (!pending_interrupt_request(request)) return false;
    if (request.vector_index == desc_.tx_vector_index) status_ &= ~STATUS_TXCIF;
    update_interrupt_state();
    return true;
}

void Uart8x::inject_received_byte(u8 data, bool bit9, bool frame_error,
                                bool parity_error) noexcept {
    if (!(ctrlb_ & CTRLB_RXEN)) return;
    if (rx_in_progress_) return;

    rx_in_progress_ = true;
    rx_is_injected_ = true;
    rx_injected_ferr_ = frame_error;
    rx_injected_perr_ = parity_error;
    rx_injected_data_ = data;
    rx_shift_reg_ = bit9 ? (static_cast<u16>(1U) << 8U) | data : data;
    status_ |= STATUS_RXSIF;

    rx_bit_duration_ = compute_bit_duration(true);
    rx_char_size_ = char_size();
    rx_total_bits_ = 1 + rx_char_size_ + ((ctrlc_ & CTRLC_PMODE_MASK) ? 1 : 0) + ((ctrlc_ & CTRLC_SBMODE) ? 2 : 1);
    rx_bits_left_ = rx_total_bits_;
    rx_cycle_accumulator_ = 0.0;
}

void Uart8x::actually_push_to_fifo(u8 data, bool bit9, bool frame_error,
                                   bool parity_error) noexcept {
    bool mpc_en = (ctrlb_ & CTRLB_MPCM);
    if (mpc_en && !bit9) return;

    if (rx_fifo_count_ < 2) {
        u8 high = bit9 ? RXDATAH_DATA8 : 0;
        // Error flags travel with the byte. PERR applies only when the mode
        // enables parity (CTRLC PMODE != 0); without a parity bit there is
        // nothing to check.
        if (frame_error) high |= RXDATAH_FERR;
        if (parity_error && (ctrlc_ & CTRLC_PMODE_MASK) != 0U) high |= RXDATAH_PERR;
        rx_fifo_[rx_fifo_write_idx_] = {data, high};
        rx_fifo_write_idx_ = (rx_fifo_write_idx_ + 1) % 2;
        rx_fifo_count_++;
        status_ |= STATUS_RXCIF;
    } else {
        rx_fifo_[rx_fifo_read_idx_].high |= RXDATAH_BUFOVF;
    }
}

bool Uart8x::consume_transmitted_byte(u16& data) noexcept {
    if (tx_output_queue_.empty()) {
        return false;
    }
    data = tx_output_queue_.front();
    tx_output_queue_.pop_front();
    return true;
}

void Uart8x::update_interrupt_state() noexcept {
    bool rif = (status_ & STATUS_RXCIF) && (ctrla_ & CTRLA_RXCIE);
    bool dreif = (status_ & STATUS_DREIF) && (ctrla_ & CTRLA_DREIE);
    bool txicif = (status_ & STATUS_TXCIF) && (ctrla_ & CTRLA_TXCIE);
    set_interrupt_pending(rif || dreif || txicif);
}

void Uart8x::drive_tx_pin(PinLevel level, bool claim) noexcept {
    if (desc_.txd_pin_address == 0) return;

    if (port_mux_) {
        port_mux_->drive_usart_tx(desc_.index, level, claim);
    } else {
        if (claim) {
            pin_mux_->claim_pin_by_address(desc_.txd_pin_address, desc_.txd_pin_bit, PinOwner::uart);
            pin_mux_->update_pin_by_address(desc_.txd_pin_address, desc_.txd_pin_bit, PinOwner::uart, true, level == PinLevel::high, false);
        } else {
            pin_mux_->release_pin_by_address(desc_.txd_pin_address, desc_.txd_pin_bit, PinOwner::uart);
        }
    }
}

void Uart8x::on_routing_changed() noexcept {
    if (!port_mux_) return;
    if (ctrlb_ & CTRLB_TXEN) {
        port_mux_->drive_usart_tx(desc_.index, PinLevel::high, true);
    }
}

} // namespace vioavr::core
