#include "vioavr/core/adc10b.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include <cmath>

namespace vioavr::core {

Adc10b::Adc10b(const Adc10bDescriptor& desc) noexcept
    : desc_(desc) {
    u16 addrs[] = {
        desc_.ctrla_address, desc_.ctrlb_address, desc_.ctrlc_address, desc_.ctrld_address,
        desc_.ctrle_address, desc_.ctrlf_address, desc_.intctrl_address, desc_.intflags_address,
        desc_.status_address, desc_.dbgctrl_address, desc_.command_address, desc_.muxpos_address,
        desc_.result_address, static_cast<u16>(desc_.result_address ? desc_.result_address + 1 : 0),
        desc_.sample_address, static_cast<u16>(desc_.sample_address ? desc_.sample_address + 1 : 0),
        desc_.winlt_address, static_cast<u16>(desc_.winlt_address ? desc_.winlt_address + 1 : 0),
        desc_.winht_address, static_cast<u16>(desc_.winht_address ? desc_.winht_address + 1 : 0),
        desc_.temp_address
    };
    u16 min_addr = 0xFFFFU;
    u16 max_addr = 0U;
    bool any = false;
    for (u16 a : addrs) {
        if (a != 0U) {
            if (a < min_addr) min_addr = a;
            if (a > max_addr) max_addr = a;
            any = true;
        }
    }
    if (any) {
        ranges_[0] = {min_addr, max_addr};
        num_ranges_ = 1;
    }
}

std::span<const AddressRange> Adc10b::mapped_ranges() const noexcept {
    return {ranges_.data(), num_ranges_};
}

bool Adc10b::is_enabled() const noexcept {
    return (ctrla_ & 0x01) != 0;
}

u8 Adc10b::get_prescaler() const noexcept {
    return ctrlb_ & 0x0F;
}

void Adc10b::reset() noexcept {
    ctrla_ = 0;
    ctrlb_ = 0;
    ctrlc_ = 0;
    ctrld_ = 0;
    ctrle_ = 0;
    ctrlf_ = 0;
    intctrl_ = 0;
    intflags_ = 0;
    status_ = 0;
    dbgctrl_ = 0;
    command_ = 0;
    muxpos_ = 0;
    result_ = 0;
    result_latch_ = 0;
    result_latch_valid_ = false;
    sample_ = 0;
    winlt_ = 0;
    winht_ = 0;
    cycles_remaining_ = 0;
    converting_ = false;
    update_interrupt_state();
}

void Adc10b::tick(u64 elapsed_cycles) noexcept {
    if (!is_enabled() || !converting_) return;

    if (cycles_remaining_ > 0) {
        if (elapsed_cycles >= cycles_remaining_) {
            cycles_remaining_ = 0;
            complete_conversion();
        } else {
            cycles_remaining_ -= elapsed_cycles;
        }
    }
}

void Adc10b::start_conversion() noexcept {
    if (!is_enabled()) return;

    u8 prescaler = get_prescaler();
    u16 presc_div;
    static const u16 presc_table[] = {2, 4, 6, 8, 10, 12, 14, 16, 20, 24, 28, 32, 40, 48, 56, 64};
    if (prescaler < 16) {
        presc_div = presc_table[prescaler];
    } else {
        presc_div = 64;
    }

    u8 sampdur = ctrle_ & 0x1F;
    if (sampdur < 2) sampdur = 2;
    u8 mode = (command_ >> 4) & 0x07;
    u8 resolution = (mode == 0x00) ? 8 : 10;
    const u8 sampnum = (ctrlf_ & 0x0FU) <= 10U ? static_cast<u8>(ctrlf_ & 0x0FU) : 10U;
    const u32 sample_count = 1U << sampnum;

    u32 total_cycles = sampdur * presc_div + resolution * presc_div + 1;
    total_cycles *= sample_count;

    converting_ = true;
    status_ |= 0x01;
    cycles_remaining_ = total_cycles;
}

void Adc10b::complete_conversion() noexcept {
    converting_ = false;
    status_ &= ~0x01;

    u16 raw = 0;
    if (signal_bank_) {
        double vref;
        u8 refsel = ctrlc_ & 0x07;
        switch (refsel) {
            case 4: vref = 1.024; break;
            case 5: vref = 2.048; break;
            case 6: vref = 4.096; break;
            case 7: vref = 2.5; break;
            default: vref = 5.0; break;
        }
        double vin = signal_bank_->voltage(muxpos_);
        if (!std::isfinite(vin)) vin = 0.0;
        if (vin > vref) vin = vref;
        if (vin < 0.0) vin = 0.0;
        raw = static_cast<u16>((vin / vref) * 1023.0 + 0.5);
    }

    const u8 sampnum = (ctrlf_ & 0x0FU) <= 10U ? static_cast<u8>(ctrlf_ & 0x0FU) : 10U;
    const u32 sample_count = 1U << sampnum;
    u8 mode = (command_ >> 4) & 0x07;
    u8 resolution = (mode == 0x00) ? 8 : 10;
    if (resolution == 8) {
        const u32 acc = static_cast<u32>((raw >> 2) & 0xFFU) * sample_count;
        result_ = static_cast<u16>(acc > 0xFFFFU ? 0xFFFFU : acc);
    } else {
        const u32 acc = static_cast<u32>(raw & 0x3FFU) * sample_count;
        result_ = static_cast<u16>(acc > 0xFFFFU ? 0xFFFFU : acc);
    }
    if ((ctrlf_ & 0x10U) != 0U && sampnum == 0U) {
        result_ = static_cast<u16>(result_ << (16U - resolution));
    }

    sample_ = raw & 0x3FF;

    intflags_ |= 0x01;

    bool wcmp_enabled = (ctrld_ & 0x07) != 0;
    if (wcmp_enabled) {
        u8 wincm = ctrld_ & 0x07;
        bool wcmp_match = false;
        switch (wincm) {
            case 1: wcmp_match = result_ < winlt_; break;
            case 2: wcmp_match = result_ > winht_; break;
            case 3: wcmp_match = result_ >= winlt_ && result_ <= winht_; break;
            case 4: wcmp_match = result_ < winlt_ || result_ > winht_; break;
            default: break;
        }
        if (wcmp_match) {
            intflags_ |= 0x04;
        }
    }

    update_interrupt_state();

    bool freerun = (ctrlf_ & 0x40) != 0;
    if (freerun) {
        start_conversion();
    }
}

void Adc10b::update_interrupt_state() noexcept {
    InterruptRequest req{};
    set_interrupt_pending(pending_interrupt_request(req));
}

bool Adc10b::pending_interrupt_request(InterruptRequest& request) const noexcept {
    u8 pending = intflags_ & intctrl_;
    if (pending & 0x01) {
        request.vector_index = desc_.resrdy_vector_index;
        return true;
    }
    if (pending & 0x04) {
        request.vector_index = desc_.wcmp_vector_index;
        return true;
    }
    return false;
}

bool Adc10b::consume_interrupt_request(InterruptRequest& request) noexcept {
    // AVR DU/DD/EA ADC10B INTFLAGS are cleared by reading RESULT or writing 1 to INTFLAGS,
    // NOT auto-cleared by hardware on ISR vector dispatch.
    u8 pending = intflags_ & intctrl_;
    if (pending & 0x01) {
        request.vector_index = desc_.resrdy_vector_index;
        return true;
    }
    if (pending & 0x04) {
        request.vector_index = desc_.wcmp_vector_index;
        return true;
    }
    return false;
}

u8 Adc10b::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.ctrlb_address) return ctrlb_;
    if (address == desc_.ctrlc_address) return ctrlc_;
    if (address == desc_.ctrld_address) return ctrld_;
    if (address == desc_.ctrle_address) return ctrle_;
    if (address == desc_.ctrlf_address) return ctrlf_;
    if (address == desc_.intctrl_address) return intctrl_;
    if (address == desc_.intflags_address) return intflags_;
    if (address == desc_.status_address) return status_;
    if (address == desc_.dbgctrl_address) return dbgctrl_;
    if (address == desc_.command_address) return command_;
    if (address == desc_.muxpos_address) return muxpos_;
    if (address == desc_.result_address) {
        result_latch_ = result_;
        result_latch_valid_ = true;
        intflags_ &= ~0x01;
        update_interrupt_state();
        return result_ & 0xFF;
    }
    if (address == desc_.result_address + 1) {
        const u16 val = result_latch_valid_ ? result_latch_ : result_;
        result_latch_valid_ = false;
        return (val >> 8) & 0xFF;
    }
    if (address == desc_.sample_address) return sample_ & 0xFF;
    if (address == desc_.sample_address + 1) return (sample_ >> 8) & 0xFF;
    if (address == desc_.winlt_address) return winlt_ & 0xFF;
    if (address == desc_.winlt_address + 1) return (winlt_ >> 8) & 0xFF;
    if (address == desc_.winht_address) return winht_ & 0xFF;
    if (address == desc_.winht_address + 1) return (winht_ >> 8) & 0xFF;
    if (address == desc_.temp_address) return 0;
    return 0;
}

void Adc10b::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        ctrla_ = value;
        if (!(value & 0x01) && converting_) {
            converting_ = false;
            cycles_remaining_ = 0;
            status_ &= ~0x01;
        }
    }
    else if (address == desc_.ctrlb_address) ctrlb_ = value & 0x0F;
    else if (address == desc_.ctrlc_address) ctrlc_ = value & 0x07;
    else if (address == desc_.ctrld_address) ctrld_ = value & 0x07;
    else if (address == desc_.ctrle_address) ctrle_ = value & 0x1F;
    else if (address == desc_.ctrlf_address) ctrlf_ = value & 0x5F;
    else if (address == desc_.intctrl_address) {
        intctrl_ = value;
        update_interrupt_state();
    }
    else if (address == desc_.intflags_address) {
        intflags_ &= ~value;
        update_interrupt_state();
    }
    else if (address == desc_.dbgctrl_address) dbgctrl_ = value;
    else if (address == desc_.command_address) {
        command_ = value;
        u8 start = value & 0x07;
        if (start == 0x00) {
            converting_ = false;
            cycles_remaining_ = 0;
            status_ &= ~0x01;
        } else if (start == 0x01) {
            start_conversion();
        }
    }
    else if (address == desc_.muxpos_address) {
        muxpos_ = value;
        u8 start = command_ & 0x07;
        if (start == 0x02) {
            start_conversion();
        }
    }
    else if (address == desc_.winlt_address) winlt_ = (winlt_ & 0xFF00) | value;
    else if (address == desc_.winlt_address + 1) winlt_ = (winlt_ & 0xFF) | (static_cast<u16>(value) << 8);
    else if (address == desc_.winht_address) winht_ = (winht_ & 0xFF00) | value;
    else if (address == desc_.winht_address + 1) winht_ = (winht_ & 0xFF) | (static_cast<u16>(value) << 8);
}

} // namespace vioavr::core
