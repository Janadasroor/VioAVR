#include "vioavr/core/spi8x.hpp"
#include "vioavr/core/port_mux.hpp"
#include <algorithm>
#include <vector>
#include "vioavr/core/evsys.hpp"

namespace vioavr::core {

Spi8x::Spi8x(const Spi8xDescriptor& descriptor) noexcept
    : desc_(descriptor)
{
    const std::array<u16, 5> addrs = {
        desc_.ctrla_address, desc_.ctrlb_address, desc_.intctrl_address,
        desc_.intflags_address, desc_.data_address
    };
    
    std::vector<u16> sorted;
    for (auto a : addrs) if (a != 0) sorted.push_back(a);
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

std::span<const AddressRange> Spi8x::mapped_ranges() const noexcept {
    size_t count = 0;
    while (count < ranges_.size() && ranges_[count].begin != 0) count++;
    return {ranges_.data(), count};
}

void Spi8x::reset() noexcept {
    ctrla_ = 0x00U;
    ctrlb_ = 0x00U;
    intctrl_ = 0x00U;
    intflags_ = 0x00U;
    data_ = 0x00U;
    tx_buffer_ = 0x00U;
    shift_register_ = 0x00U;
    rx_byte_ = 0x00U;
    tx_buffer_full_ = false;
    rx_fifo_[0] = 0x00U;
    rx_fifo_[1] = 0x00U;
    rx_fifo_count_ = 0U;
    transfer_in_progress_ = false;
    transfer_cycles_elapsed_ = 0;
    transfer_duration_ = 32U;
    intflags_read_since_if_ = false;
    intflags_read_since_wrcol_ = false;
    slave_sck_last_ = false;
    slave_bits_ = 0U;
    slave_rx_ = 0U;
    set_interrupt_pending(false);
}

void Spi8x::abort_transfer() noexcept {
    transfer_in_progress_ = false;
    transfer_cycles_elapsed_ = 0;
    tx_buffer_full_ = false;
    slave_bits_ = 0U;
    slave_rx_ = 0U;
}

void Spi8x::update_interrupt_state() noexcept {
    if (is_buffer_mode()) {
        const bool pending =
            ((intflags_ & INTFLAGS_RXCIF) && (intctrl_ & INTCTRL_RXCIE)) ||
            ((intflags_ & INTFLAGS_TXCIF) && (intctrl_ & INTCTRL_TXCIE)) ||
            ((intflags_ & INTFLAGS_DREIF) && (intctrl_ & INTCTRL_DREIE)) ||
            ((intflags_ & INTFLAGS_SSIF)  && (intctrl_ & INTCTRL_SSIE));
        set_interrupt_pending(pending);
    } else {
        set_interrupt_pending((intflags_ & INTFLAGS_IF) && (intctrl_ & INTCTRL_IE));
    }
}

void Spi8x::service_slave_and_ss() noexcept {
    if (!port_mux_) return;

    const bool is_master = (ctrla_ & CTRLA_MASTER) != 0U;
    if (is_master) {
        // SSD=0 enables SS input fault detection in Master mode (do not fault on self-driven SS).
        if (!transfer_in_progress_ &&
            (ctrlb_ & CTRLB_SSD) == 0U &&
            port_mux_->get_spi_ss_level(desc_.index) == PinLevel::low) {
            ctrla_ &= static_cast<u8>(~CTRLA_MASTER);
            abort_transfer();
            if (is_buffer_mode()) {
                intflags_ |= INTFLAGS_SSIF;
            } else {
                intflags_ |= INTFLAGS_IF;
            }
            update_interrupt_state();
        }
        return;
    }

    // Slave mode: clocked by external SCK while SS is low.
    if (port_mux_->get_spi_ss_level(desc_.index) == PinLevel::high) {
        port_mux_->drive_spi_miso(desc_.index, PinLevel::high, false);
        slave_bits_ = 0U;
        slave_rx_ = 0U;
        slave_sck_last_ = (ctrlb_ & 0x02U) != 0U;
        return;
    }

    const bool sck = port_mux_->get_spi_sck_level(desc_.index) == PinLevel::high;
    const bool cpol = (ctrlb_ & 0x02U) != 0U;
    const bool cpha = (ctrlb_ & 0x01U) != 0U;
    const bool dord = (ctrla_ & CTRLA_DORD) != 0U;

    auto drive_slave_miso_bit = [&](u8 bit_idx) noexcept {
        if (bit_idx >= 8U) return;
        const u8 wire_pos = dord ? bit_idx : static_cast<u8>(7U - bit_idx);
        const bool miso_bit = ((shift_register_ >> wire_pos) & 1U) != 0U;
        port_mux_->drive_spi_miso(desc_.index, miso_bit ? PinLevel::high : PinLevel::low, true);
    };

    if (sck == slave_sck_last_) {
        if (!cpha && slave_bits_ == 0U) {
            drive_slave_miso_bit(0U);
        }
        return;
    }
    slave_sck_last_ = sck;

    const bool sample_edge = cpha ? (sck == cpol) : (sck != cpol);
    if (!sample_edge) {
        drive_slave_miso_bit(slave_bits_);
    } else {
        const bool mosi = port_mux_->get_spi_mosi_level(desc_.index) == PinLevel::high;
        if (dord) {
            slave_rx_ = static_cast<u8>((slave_rx_ >> 1U) | (mosi ? 0x80U : 0x00U));
        } else {
            slave_rx_ = static_cast<u8>((slave_rx_ << 1U) | (mosi ? 1U : 0U));
        }
        ++slave_bits_;
        if (slave_bits_ >= 8U) {
            const u8 received = slave_rx_;
            slave_bits_ = 0U;
            slave_rx_ = 0U;
            if (is_buffer_mode()) {
                if (rx_fifo_count_ >= 2U) {
                    intflags_ |= INTFLAGS_BUFOVF;
                } else {
                    rx_fifo_[rx_fifo_count_++] = received;
                }
                data_ = rx_fifo_[0];
                intflags_ |= INTFLAGS_RXCIF | INTFLAGS_TXCIF;
                if (tx_buffer_full_) {
                    shift_register_ = tx_buffer_;
                    tx_buffer_full_ = false;
                    intflags_ |= INTFLAGS_DREIF;
                }
            } else {
                data_ = received;
                intflags_ |= INTFLAGS_IF;
            }
            update_interrupt_state();
        }
    }
}

void Spi8x::tick(u64 elapsed_cycles) noexcept {
    if (!(ctrla_ & CTRLA_ENABLE)) return;

    const bool dord = (ctrla_ & CTRLA_DORD) != 0U;
    const bool cpol = (ctrlb_ & 0x02U) != 0U;
    const bool cpha = (ctrlb_ & 0x01U) != 0U;

    for (u64 i = 0; i < elapsed_cycles; ++i) {
        service_slave_and_ss();
        if (!(ctrla_ & CTRLA_MASTER)) {
            continue;
        }

        if (transfer_in_progress_) {
            if (port_mux_) {
                u64 bit_duration = transfer_duration_ / 8U;
                if (bit_duration == 0U) bit_duration = 1U;
                u64 phase = transfer_cycles_elapsed_ % bit_duration;
                u8 bit_idx = static_cast<u8>(transfer_cycles_elapsed_ / bit_duration);
                if (bit_idx > 7U) bit_idx = 7U;
                const u8 wire_pos = dord ? bit_idx : static_cast<u8>(7U - bit_idx);

                const bool mosi = ((shift_register_ >> wire_pos) & 1U) != 0U;
                port_mux_->drive_spi_mosi(desc_.index, mosi ? PinLevel::high : PinLevel::low);

                const bool first_half = (phase < (bit_duration / 2U));
                // Leading edge drives !CPOL; trailing edge drives CPOL.
                const bool sck = first_half ? !cpol : cpol;
                port_mux_->drive_spi_sck(desc_.index, sck ? PinLevel::high : PinLevel::low);

                const u64 sample_phase = cpha ? (bit_duration - 1U) : ((bit_duration / 2U) > 0U ? (bit_duration / 2U) - 1U : 0U);
                if (phase == sample_phase) {
                    const bool miso = port_mux_->get_spi_miso_level(desc_.index) == PinLevel::high;
                    if (miso) rx_byte_ |= static_cast<u8>(1U << wire_pos);
                }

                port_mux_->drive_spi_ss(desc_.index, PinLevel::low);
            }

            transfer_cycles_elapsed_++;

            if (transfer_cycles_elapsed_ >= transfer_duration_) {
                transfer_in_progress_ = false;
                if (is_buffer_mode()) {
                    if (rx_fifo_count_ >= 2U) {
                        intflags_ |= INTFLAGS_BUFOVF;
                    } else {
                        rx_fifo_[rx_fifo_count_++] = rx_byte_;
                    }
                    intflags_ |= INTFLAGS_RXCIF | INTFLAGS_TXCIF;
                } else {
                    intflags_ |= INTFLAGS_IF;
                }

                // Finalize Master pins
                if (port_mux_ && (ctrla_ & CTRLA_MASTER)) {
                    port_mux_->drive_spi_sck(desc_.index, cpol ? PinLevel::high : PinLevel::low);
                    port_mux_->drive_spi_ss(desc_.index, PinLevel::high);
                }

                data_ = is_buffer_mode() ? rx_fifo_[0] : rx_byte_;

                // Auto-load next byte if available
                if (tx_buffer_full_) {
                    shift_register_ = tx_buffer_;
                    rx_byte_ = 0;
                    tx_buffer_full_ = false;
                    if (is_buffer_mode()) {
                        intflags_ |= INTFLAGS_DREIF;
                    }
                    transfer_in_progress_ = true;
                    transfer_cycles_elapsed_ = 0;
                }
                update_interrupt_state();
            }
        } else if (tx_buffer_full_) {
            // Start delayed transfer
            shift_register_ = tx_buffer_;
            rx_byte_ = 0;
            tx_buffer_full_ = false;
            if (is_buffer_mode()) {
                intflags_ |= INTFLAGS_DREIF;
            }
            transfer_in_progress_ = true;
            transfer_cycles_elapsed_ = 0;
            update_interrupt_state();
        }
    }
}

u8 Spi8x::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.ctrlb_address) return ctrlb_;
    if (address == desc_.intctrl_address) return intctrl_;
    if (address == desc_.intflags_address) {
        if (!is_buffer_mode()) {
            if (intflags_ & INTFLAGS_IF) intflags_read_since_if_ = true;
            if (intflags_ & INTFLAGS_WRCOL) intflags_read_since_wrcol_ = true;
        }
        return intflags_;
    }
    if (address == desc_.data_address) {
        u8 val = data_;
        if (is_buffer_mode()) {
            if (rx_fifo_count_ > 0U) {
                val = rx_fifo_[0];
                rx_fifo_[0] = rx_fifo_[1];
                rx_fifo_[1] = 0U;
                --rx_fifo_count_;
                data_ = rx_fifo_[0];
            }
            if (rx_fifo_count_ == 0U) {
                intflags_ &= static_cast<u8>(~INTFLAGS_RXCIF);
            }
            intflags_ &= static_cast<u8>(~INTFLAGS_BUFOVF);
        } else {
            if ((intflags_ & INTFLAGS_IF) && intflags_read_since_if_) {
                intflags_ &= static_cast<u8>(~INTFLAGS_IF);
            }
            if ((intflags_ & INTFLAGS_WRCOL) && intflags_read_since_wrcol_) {
                intflags_ &= static_cast<u8>(~INTFLAGS_WRCOL);
            }
            intflags_read_since_if_ = false;
            intflags_read_since_wrcol_ = false;
        }
        update_interrupt_state();
        return val;
    }
    return 0U;
}

void Spi8x::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        u8 old_ctrla = ctrla_;
        ctrla_ = value;
        const bool now_enabled = (value & CTRLA_ENABLE) != 0U;
        const bool now_master = (value & CTRLA_MASTER) != 0U;
        if (!now_enabled || ((old_ctrla & CTRLA_MASTER) && !now_master)) {
            abort_transfer();
        }
        if (port_mux_) {
            if (!now_enabled) {
                port_mux_->drive_spi_mosi(desc_.index, PinLevel::high, false);
                port_mux_->drive_spi_sck(desc_.index, PinLevel::high, false);
                port_mux_->drive_spi_ss(desc_.index, PinLevel::high, false);
                port_mux_->drive_spi_miso(desc_.index, PinLevel::high, false);
            } else if (!(old_ctrla & CTRLA_ENABLE)) {
                port_mux_->drive_spi_mosi(desc_.index, PinLevel::high, now_master);
                port_mux_->drive_spi_sck(desc_.index, (ctrlb_ & 0x02U) ? PinLevel::high : PinLevel::low, now_master);
                if (now_master) {
                    port_mux_->drive_spi_ss(desc_.index, PinLevel::high, true);
                    port_mux_->drive_spi_miso(desc_.index, PinLevel::high, false);
                }
            }
        }
    }
    else if (address == desc_.ctrlb_address) {
        const bool was_buf = is_buffer_mode();
        ctrlb_ = value;
        if (!was_buf && is_buffer_mode()) {
            intflags_ |= INTFLAGS_DREIF;
        }
        update_interrupt_state();
    }
    else if (address == desc_.intctrl_address) {
        intctrl_ = value;
        update_interrupt_state();
    }
    else if (address == desc_.intflags_address) {
        if (is_buffer_mode()) {
            intflags_ &= static_cast<u8>(~(value & (INTFLAGS_TXCIF | INTFLAGS_SSIF)));
        } else {
            intflags_ &= static_cast<u8>(~(value & (INTFLAGS_IF | INTFLAGS_WRCOL)));
        }
        update_interrupt_state();
    }
    else if (address == desc_.data_address) {
        if (!(ctrla_ & CTRLA_ENABLE)) return;

        if (!is_buffer_mode()) {
            if (intflags_read_since_if_) {
                intflags_ &= static_cast<u8>(~INTFLAGS_IF);
                intflags_read_since_if_ = false;
            }
            if (intflags_read_since_wrcol_) {
                intflags_ &= static_cast<u8>(~INTFLAGS_WRCOL);
                intflags_read_since_wrcol_ = false;
            }
            if (!(ctrla_ & CTRLA_MASTER)) {
                shift_register_ = value;
                tx_buffer_full_ = false;
                update_interrupt_state();
                return;
            }
            if (transfer_in_progress_ || tx_buffer_full_) {
                intflags_ |= INTFLAGS_WRCOL;
                update_interrupt_state();
                return;
            }
        } else {
            if (!(ctrla_ & CTRLA_MASTER)) {
                if (slave_bits_ > 0U) {
                    if (tx_buffer_full_) return;
                    tx_buffer_ = value;
                    tx_buffer_full_ = true;
                    intflags_ &= static_cast<u8>(~INTFLAGS_DREIF);
                } else {
                    shift_register_ = value;
                    tx_buffer_full_ = false;
                    intflags_ |= INTFLAGS_DREIF;
                }
                update_interrupt_state();
                return;
            }
            if (tx_buffer_full_) {
                return;
            }
        }

        tx_buffer_ = value;
        tx_buffer_full_ = true;
        if (is_buffer_mode()) {
            intflags_ &= static_cast<u8>(~INTFLAGS_DREIF);
        }

        if (!transfer_in_progress_) {
            // Start immediately if idle
            shift_register_ = tx_buffer_;
            rx_byte_ = 0;
            tx_buffer_full_ = false;
            if (is_buffer_mode()) {
                intflags_ |= INTFLAGS_DREIF;
            }
            transfer_in_progress_ = true;
            transfer_cycles_elapsed_ = 0;
        }

        // Recalculate duration in case it changed
        u32 divisor = 4; // Default is /4
        u8 presc = (ctrla_ >> 1) & 0x03U;
        switch (presc) {
            case 0: divisor = 4; break;
            case 1: divisor = 16; break;
            case 2: divisor = 64; break;
            case 3: divisor = 128; break;
            default: divisor = 4; break;
        }
        if (ctrla_ & CTRLA_CLK2X) divisor /= 2; // CLK2X is CTRLA bit 4
        transfer_duration_ = static_cast<u64>(divisor) * 8U;
        update_interrupt_state();
    }
}

bool Spi8x::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if (is_buffer_mode()) {
        const bool pending =
            ((intflags_ & INTFLAGS_RXCIF) && (intctrl_ & INTCTRL_RXCIE)) ||
            ((intflags_ & INTFLAGS_TXCIF) && (intctrl_ & INTCTRL_TXCIE)) ||
            ((intflags_ & INTFLAGS_DREIF) && (intctrl_ & INTCTRL_DREIE)) ||
            ((intflags_ & INTFLAGS_SSIF)  && (intctrl_ & INTCTRL_SSIE));
        if (pending) {
            request = {desc_.vector_index, 0U};
            return true;
        }
        return false;
    }
    if ((intflags_ & INTFLAGS_IF) && (intctrl_ & INTCTRL_IE)) {
        request = {desc_.vector_index, 0U};
        return true;
    }
    return false;
}

bool Spi8x::consume_interrupt_request(InterruptRequest& request) noexcept {
    // AVR8X SPI INTFLAGS.IF is cleared by software W1C or reading/accessing DATA, not vector entry.
    return pending_interrupt_request(request);
}
    
void Spi8x::set_event_system(EventSystem* evsys) noexcept {
    evsys_ = evsys;
    // SPI on 4809 doesn't have a direct EVSYS user register in some docs,
    // but the descriptor allows for it if the device metadata includes it.
    // We'll leave it prepared for future expansion or specific device needs.
}

} // namespace vioavr::core
