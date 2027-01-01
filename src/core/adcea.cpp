#include "vioavr/core/adcea.hpp"
#include <cmath>
#include "vioavr/core/analog_signal_bank.hpp"

namespace vioavr::core {

AdcEa::AdcEa(const AdcEaDescriptor& desc) noexcept
    : desc_(desc) {
    u16 addrs[] = {
        desc_.ctrla_address, desc_.ctrlb_address, desc_.ctrlc_address, desc_.ctrld_address,
        desc_.intctrl_address, desc_.intflags_address, desc_.status_address, desc_.dbgctrl_address,
        desc_.ctrle_address, desc_.ctrlf_address, desc_.command_address, desc_.pgactrl_address,
        desc_.muxpos_address, desc_.muxneg_address,
        desc_.result_address, static_cast<u16>(desc_.result_address ? desc_.result_address + 1 : 0),
        static_cast<u16>(desc_.result_address ? desc_.result_address + 2 : 0),
        static_cast<u16>(desc_.result_address ? desc_.result_address + 3 : 0),
        desc_.sample_address, static_cast<u16>(desc_.sample_address ? desc_.sample_address + 1 : 0),
        desc_.temp0_address, desc_.temp1_address, desc_.temp2_address,
        desc_.winlt_address, static_cast<u16>(desc_.winlt_address ? desc_.winlt_address + 1 : 0),
        desc_.winht_address, static_cast<u16>(desc_.winht_address ? desc_.winht_address + 1 : 0)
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

std::span<const AddressRange> AdcEa::mapped_ranges() const noexcept {
    return {ranges_.data(), num_ranges_};
}

bool AdcEa::is_enabled() const noexcept {
    return (ctrla_ & 0x01) != 0;
}

u8 AdcEa::get_prescaler() const noexcept {
    return ctrlb_ & 0x0F;
}

u8 AdcEa::get_resolution() const noexcept {
    u8 mode = (command_ >> 4) & 0x07;
    switch (mode) {
        case 0x00: return 8;
        case 0x01: return 10;
        case 0x02: return 12;
        default: return 12;
    }
}

u8 AdcEa::get_pga_gain() const noexcept {
    u8 gain_bits = (pgactrl_ >> 5) & 0x07;
    switch (gain_bits) {
        case 0: return 1;
        case 1: return 2;
        case 2: return 4;
        case 3: return 8;
        case 4: return 16;
        default: return 1;
    }
}

void AdcEa::reset() noexcept {
    ctrla_ = 0;
    ctrlb_ = 0;
    ctrlc_ = 0;
    ctrld_ = 0;
    intctrl_ = 0;
    intflags_ = 0;
    status_ = 0;
    dbgctrl_ = 0;
    ctrle_ = 0;
    ctrlf_ = 0;
    command_ = 0;
    pgactrl_ = 0;
    muxpos_ = 0;
    muxneg_ = 0;
    result_ = 0;
    result_latch_ = 0;
    sample_ = 0;
    sample_latch_ = 0;
    temp0_ = 0;
    temp1_ = 0;
    temp2_ = 0;
    winlt_ = 0;
    winht_ = 0;
    cycles_remaining_ = 0;
    converting_ = false;
    update_interrupt_state();
}

void AdcEa::tick(u64 elapsed_cycles) noexcept {
    if (!is_enabled() || !converting_) return;

    if (cycles_remaining_ > 0) {
        if (elapsed_cycles >= cycles_remaining_) {
            cycles_remaining_ = 0;
            complete_conversion();
        } else {
            cycles_remaining_ -= static_cast<u32>(elapsed_cycles);
        }
    }
}

void AdcEa::start_conversion() noexcept {
    if (!is_enabled() || converting_) return;

    u8 prescaler = get_prescaler();
    static const u16 presc_table[] = {2, 4, 6, 8, 10, 12, 14, 16, 20, 24, 28, 32, 40, 48, 56, 64};
    u16 presc_div = (prescaler < 16) ? presc_table[prescaler] : 64;

    u8 sampdur = ctrle_;
    if (sampdur < 2) sampdur = 2;

    u8 resolution = get_resolution();
    const u8 sampnum = (ctrlf_ & 0x0FU) <= 10U ? static_cast<u8>(ctrlf_ & 0x0FU) : 10U;
    const u32 sample_count = 1U << sampnum;

    u32 total_cycles = (sampdur * sample_count + resolution + 1) * presc_div;

    converting_ = true;
    status_ |= 0x01;
    cycles_remaining_ = total_cycles;
}

void AdcEa::complete_conversion() noexcept {
    converting_ = false;
    status_ &= ~0x01;

    u32 raw = 0;
    i32 signed_sample = 0;
    u32 acc_unsigned = 0;
    i32 acc_signed = 0;
    u8 resolution = get_resolution();
    const bool diff = (command_ & 0x80) != 0;
    const u8 sampnum = (ctrlf_ & 0x0FU) <= 10U ? static_cast<u8>(ctrlf_ & 0x0FU) : 10U;
    const u32 sample_count = 1U << sampnum;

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

        u8 gain = get_pga_gain();

        if (diff) {
            double vpos = signal_bank_->voltage(muxpos_ & 0x3F);
            double vneg = signal_bank_->voltage(muxneg_ & 0x3F);
            double vin = (vpos - vneg) * gain;
            if (!std::isfinite(vin)) vin = 0.0;
            if (vin > vref) vin = vref;
            if (vin < -vref) vin = -vref;
            const i32 half_scale = 1 << (resolution - 1);
            i32 signed_val = static_cast<i32>(std::llround((vin / vref) * static_cast<double>(half_scale - 1)));
            if (signed_val > half_scale - 1) signed_val = half_scale - 1;
            if (signed_val < -half_scale) signed_val = -half_scale;
            signed_sample = signed_val;
            acc_signed = signed_val * static_cast<i32>(sample_count);
            raw = static_cast<u32>(static_cast<u16>(static_cast<i16>(signed_val)));
        } else {
            double vin = signal_bank_->voltage(muxpos_ & 0x3F);
            vin *= gain;
            if (!std::isfinite(vin)) vin = 0.0;
            if (vin > vref) vin = vref;
            if (vin < 0.0) vin = 0.0;
            u16 max_val = (1 << resolution) - 1;
            raw = static_cast<u32>((vin / vref) * max_val + 0.5);
            if (raw > max_val) raw = max_val;
            acc_unsigned = raw * sample_count;
        }
    }

    bool leftadj = (ctrlf_ & 0x10) != 0;
    const u32 result_raw = diff ? static_cast<u32>(acc_signed) : acc_unsigned;
    if (leftadj) {
        const u8 eff_bits = static_cast<u8>(resolution + sampnum);
        const u8 shift = (eff_bits < 16U) ? static_cast<u8>(16U - eff_bits) : 0U;
        result_ = result_raw << shift;
    } else {
        result_ = result_raw;
    }

    sample_ = static_cast<u16>(raw & 0xFFFF);

    if ((ctrla_ & 0x20) != 0) {
        int temp_val = static_cast<int>(temperature_ * tos_slope_ + tos_offset_ + 0.5);
        temp0_ = static_cast<u8>(temp_val & 0xFF);
        temp1_ = static_cast<u8>((temp_val >> 8) & 0x0F);
        temp2_ = static_cast<u8>(static_cast<int>((temperature_ - 27.0) * 256.0 + 0.5) & 0xFF);
    }

    intflags_ |= 0x03; // RESRDY | SAMPRDY

    bool wcmp_enabled = (ctrld_ & 0x07) != 0;
    if (wcmp_enabled) {
        u8 wincm = ctrld_ & 0x07;
        bool winsrc = (ctrld_ & 0x08) != 0;
        bool wcmp_match = false;
        if (diff) {
            const i32 cmp_val = winsrc ? static_cast<i32>(signed_sample) : static_cast<i32>(result_);
            const i32 lt = static_cast<i32>(static_cast<i16>(winlt_));
            const i32 ht = static_cast<i32>(static_cast<i16>(winht_));
            switch (wincm) {
                case 1: wcmp_match = cmp_val < lt; break;
                case 2: wcmp_match = cmp_val > ht; break;
                case 3: wcmp_match = cmp_val >= lt && cmp_val <= ht; break;
                case 4: wcmp_match = cmp_val < lt || cmp_val > ht; break;
                default: break;
            }
        } else {
            const u32 cmp_val = winsrc ? static_cast<u32>(sample_) : result_;
            switch (wincm) {
                case 1: wcmp_match = cmp_val < winlt_; break;
                case 2: wcmp_match = cmp_val > winht_; break;
                case 3: wcmp_match = cmp_val >= winlt_ && cmp_val <= winht_; break;
                case 4: wcmp_match = cmp_val < winlt_ || cmp_val > winht_; break;
                default: break;
            }
        }
        if (wcmp_match) {
            intflags_ |= 0x04;
        }
    }

    update_interrupt_state();

    bool freerun = (ctrlf_ & 0x20) != 0;
    if (freerun) {
        start_conversion();
    }
}

void AdcEa::update_interrupt_state() noexcept {
    InterruptRequest req{};
    set_interrupt_pending(pending_interrupt_request(req));
}

bool AdcEa::pending_interrupt_request(InterruptRequest& request) const noexcept {
    u8 pending = intflags_ & intctrl_;
    if (pending & 0x01) {
        request.vector_index = desc_.resrdy_vector_index;
        request.source_id = 0;
        return true;
    }
    if (pending & 0x02) {
        request.vector_index = desc_.samprdy_vector_index;
        request.source_id = 0;
        return true;
    }
    if (pending & 0x20) {
        request.vector_index = desc_.error_vector_index;
        request.source_id = 0;
        return true;
    }
    if (pending & (0x04 | 0x08 | 0x10)) {
        request.vector_index = (desc_.error_vector_index != 0) ? desc_.error_vector_index : desc_.resrdy_vector_index;
        request.source_id = 0;
        return true;
    }
    return false;
}

bool AdcEa::consume_interrupt_request(InterruptRequest& request) noexcept {
    // AVR-EA interrupt flags are W1C (or cleared by reading RESULT/SAMPLE);
    // they are NOT auto-cleared on ISR entry.
    return pending_interrupt_request(request);
}

u8 AdcEa::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.ctrlb_address) return ctrlb_;
    if (address == desc_.ctrlc_address) return ctrlc_;
    if (address == desc_.ctrld_address) return ctrld_;
    if (address == desc_.intctrl_address) return intctrl_;
    if (address == desc_.intflags_address) return intflags_;
    if (address == desc_.status_address) return status_;
    if (address == desc_.dbgctrl_address) return dbgctrl_;
    if (address == desc_.ctrle_address) return ctrle_;
    if (address == desc_.ctrlf_address) return ctrlf_;
    if (address == desc_.command_address) return command_;
    if (address == desc_.pgactrl_address) return pgactrl_;
    if (address == desc_.muxpos_address) return muxpos_;
    if (address == desc_.muxneg_address) return muxneg_;
    if (address == desc_.result_address) {
        result_latch_ = result_;
        intflags_ &= ~0x01;
        update_interrupt_state();
        return result_latch_ & 0xFF;
    }
    if (address == desc_.result_address + 1) return (result_latch_ >> 8) & 0xFF;
    if (address == desc_.result_address + 2) return (result_latch_ >> 16) & 0xFF;
    if (address == desc_.result_address + 3) return (result_latch_ >> 24) & 0xFF;
    if (address == desc_.sample_address) {
        sample_latch_ = sample_;
        intflags_ &= ~0x02;
        update_interrupt_state();
        return sample_latch_ & 0xFF;
    }
    if (address == desc_.sample_address + 1) return (sample_latch_ >> 8) & 0xFF;
    if (address == desc_.temp0_address) return temp0_;
    if (address == desc_.temp1_address) return temp1_;
    if (address == desc_.temp2_address) return temp2_;
    if (address == desc_.winlt_address) return winlt_ & 0xFF;
    if (address == desc_.winlt_address + 1) return (winlt_ >> 8) & 0xFF;
    if (address == desc_.winht_address) return winht_ & 0xFF;
    if (address == desc_.winht_address + 1) return (winht_ >> 8) & 0xFF;
    return 0;
}

void AdcEa::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        ctrla_ = value & 0xA1;
        if (!(value & 0x01) && converting_) {
            converting_ = false;
            cycles_remaining_ = 0;
            status_ &= ~0x01;
        }
    }
    else if (address == desc_.ctrlb_address) ctrlb_ = value & 0x0F;
    else if (address == desc_.ctrlc_address) ctrlc_ = value & 0x07;
    else if (address == desc_.ctrld_address) ctrld_ = value & 0x0F;
    else if (address == desc_.intctrl_address) {
        intctrl_ = value;
        update_interrupt_state();
    }
    else if (address == desc_.intflags_address) {
        intflags_ &= ~value;
        update_interrupt_state();
    }
    else if (address == desc_.dbgctrl_address) dbgctrl_ = value & 0x01;
    else if (address == desc_.ctrle_address) ctrle_ = value;
    else if (address == desc_.ctrlf_address) ctrlf_ = value & 0x7F;
    else if (address == desc_.pgactrl_address) pgactrl_ = value;
    else if (address == desc_.muxpos_address) {
        muxpos_ = value;
        u8 start = command_ & 0x07;
        if (start == 0x02) {
            start_conversion();
        }
    }
    else if (address == desc_.muxneg_address) {
        muxneg_ = value;
    }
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
    else if (address == desc_.winlt_address) winlt_ = (winlt_ & 0xFF00) | value;
    else if (address == desc_.winlt_address + 1) winlt_ = (winlt_ & 0xFF) | (static_cast<u16>(value) << 8);
    else if (address == desc_.winht_address) winht_ = (winht_ & 0xFF00) | value;
    else if (address == desc_.winht_address + 1) winht_ = (winht_ & 0xFF) | (static_cast<u16>(value) << 8);
}

} // namespace vioavr::core
