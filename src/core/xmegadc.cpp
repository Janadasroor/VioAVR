#include "vioavr/core/xmegadc.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace vioavr::core {

XmegaAdc::XmegaAdc(const XmegaAdcDescriptor& desc) noexcept : desc_(desc) {
    std::vector<u16> addrs;
    auto add_if = [&](u16 a) { if (a) addrs.push_back(a); };

    add_if(desc_.ctrla_address);
    add_if(desc_.ctrlb_address);
    add_if(desc_.refctrl_address);
    add_if(desc_.evctrl_address);
    add_if(desc_.prescaler_address);
    add_if(desc_.intflags_address);
    if (desc_.ctrla_address && desc_.intflags_address != desc_.ctrla_address + 6) {
        add_if(static_cast<u16>(desc_.ctrla_address + 6));
    }
    add_if(desc_.temp_address);
    add_if(desc_.sampctrl_address);
    add_if(desc_.cal_address);
    add_if(desc_.cal_address + 1);
    add_if(desc_.cal_address + 2);
    add_if(desc_.cal_address + 3);
    add_if(desc_.ch0res_address);
    add_if(desc_.ch0res_address + 1);
    add_if(desc_.cmp_address);
    add_if(desc_.cmp_address + 1);
    add_if(ch0_ctrl_address());
    add_if(desc_.muxctrl_address);
    add_if(desc_.ch_intctrl_address);

    std::sort(addrs.begin(), addrs.end());
    addrs.erase(std::unique(addrs.begin(), addrs.end()), addrs.end());

    size_t count = 0;
    if (!addrs.empty()) {
        u16 start = addrs[0], end = addrs[0];
        for (size_t i = 1; i < addrs.size(); ++i) {
            if (addrs[i] == end + 1) { end = addrs[i]; }
            else {
                ranges_[count++] = {start, end};
                start = addrs[i]; end = addrs[i];
                if (count >= ranges_.size()) break;
            }
        }
        if (count < ranges_.size()) ranges_[count++] = {start, end};
    }
    num_ranges_ = count;
}

void XmegaAdc::reset() noexcept {
    ctrla_ = 0;
    ctrlb_ = 0;
    refctrl_ = 0;
    evctrl_ = 0;
    intflags_ = 0;
    prescaler_ = 0;
    temp_ = 0;
    sampctrl_ = 0;
    ch0_ctrl_ = 0;
    muxctrl_ = 0;
    ch_intctrl_ = 0;
    ch0res_ = 0;
    cmp_ = 0;
    ch0res_latch_ = 0;
    ch0res_latch_valid_ = false;
    state_ = AdcPhase::idle;
    fractional_cycles_ = 0;
    cycles_remaining_ = 0;
}

bool XmegaAdc::is_12bit() const noexcept {
    const u8 res = (ctrlb_ >> 1U) & 0x03U;
    return res == 0x00U || res == 0x03U;
}

u32 XmegaAdc::conversion_cycles() const noexcept {
    return is_12bit() ? 21U : 13U;
}

u16 XmegaAdc::adc_cycle_divider() const noexcept {
    u8 div = prescaler_ & 0x07U;
    return static_cast<u16>(4U << div);
}

void XmegaAdc::start_conversion() noexcept {
    if (!is_enabled()) return;
    state_ = AdcPhase::converting;
    cycles_remaining_ = conversion_cycles();
}

void XmegaAdc::complete_conversion() noexcept {
    double vref = 5.0;
    switch ((refctrl_ >> 4) & 0x07U) {
        case 0: vref = 1.0; break;    // INT1V (0x00)
        case 1: vref = 5.0; break;    // INTVCC (0x10)
        case 2: vref = 5.0; break;    // AREFA (0x20)
        case 3: vref = 5.0; break;    // AREFB (0x30)
        case 4: vref = 2.5; break;    // INTVCC2 (0x40 = VCC/2)
        default: vref = 5.0; break;
    }

    double vin = 0.0;
    u8 muxpos = 0;
    if (desc_.muxctrl_address) {
        muxpos = static_cast<u8>((muxctrl_ >> 3) & 0x0FU);
    }

    if (signal_bank_) {
        vin = signal_bank_->voltage(muxpos);
        if ((ch0_ctrl_ & 0x03U) == 0x02U || (ch0_ctrl_ & 0x03U) == 0x03U) {
            const u8 muxneg = static_cast<u8>(muxctrl_ & 0x07U);
            vin -= signal_bank_->voltage(muxneg);
        }
    }
    if (!std::isfinite(vin)) {
        vin = 0.0;
    }

    const u8 res_mode = (ctrlb_ >> 1U) & 0x03U;
    const bool is_signed = (ctrlb_ & 0x10U) != 0U;
    const bool left_adj = (res_mode == 0x03U);

    if (is_signed) {
        const i32 min_val = is_12bit() ? -2048 : -128;
        const i32 max_val = is_12bit() ? 2047 : 127;
        i32 sval = static_cast<i32>(std::clamp(vin / vref * static_cast<double>(max_val),
                                               static_cast<double>(min_val),
                                               static_cast<double>(max_val)));
        ch0res_ = left_adj ? static_cast<u16>(static_cast<i16>(sval) << 4)
                           : static_cast<u16>(static_cast<i16>(sval));
    } else {
        const u32 max_val = is_12bit() ? 4095U : 255U;
        const u32 raw = static_cast<u32>(std::clamp(vin / vref * static_cast<double>(max_val),
                                                    0.0,
                                                    static_cast<double>(max_val)));
        ch0res_ = left_adj ? static_cast<u16>((raw & max_val) << 4)
                           : static_cast<u16>(raw & max_val);
    }

    // CH0.INTCTRL INTMODE[1:0] at bits [3:2]: 0=COMPLETE, 1=BELOW CMP, 2=ABOVE CMP, 3=reserved
    const u8 intmode = (ch_intctrl_ >> 2U) & 0x03U;
    bool set_if = false;
    if (intmode == 0x00U) {
        set_if = true;
    } else if (intmode == 0x01U) {
        set_if = is_signed ? (static_cast<i16>(ch0res_) < static_cast<i16>(cmp_)) : (ch0res_ < cmp_);
    } else if (intmode == 0x02U) {
        set_if = is_signed ? (static_cast<i16>(ch0res_) > static_cast<i16>(cmp_)) : (ch0res_ > cmp_);
    }
    if (set_if) {
        intflags_ |= 0x01U;
    }

    if (is_free_running()) {
        cycles_remaining_ = conversion_cycles();
    } else {
        state_ = AdcPhase::idle;
    }

    update_interrupt_state();
}

void XmegaAdc::tick(u64 elapsed_cycles) noexcept {
    if (!is_enabled() || state_ != AdcPhase::converting) return;

    u16 divider = adc_cycle_divider();
    u64 total = elapsed_cycles + fractional_cycles_;
    u64 adc_ticks = total / divider;
    fractional_cycles_ = total % divider;

    for (u64 t = 0; t < adc_ticks; ++t) {
        if (cycles_remaining_ > 0) cycles_remaining_--;
        if (cycles_remaining_ == 0) {
            complete_conversion();
            if (state_ != AdcPhase::converting) break;
        }
    }
}

u8 XmegaAdc::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.ctrlb_address) return ctrlb_;
    if (ch0_ctrl_address() && address == ch0_ctrl_address()) return ch0_ctrl_;
    if (address == desc_.muxctrl_address) return muxctrl_;
    if (address == desc_.refctrl_address) return refctrl_;
    if (address == desc_.ch_intctrl_address) return ch_intctrl_;
    if (address == desc_.evctrl_address) return evctrl_;
    if (address == desc_.intflags_address) return intflags_;
    if (desc_.ctrla_address && address == desc_.ctrla_address + 6) return intflags_;
    if (address == desc_.prescaler_address) return prescaler_;
    if (address == desc_.temp_address) return temp_;
    if (address == desc_.sampctrl_address) return sampctrl_;

    // CAL (4 bytes)
    if (desc_.cal_address && address >= desc_.cal_address && address < desc_.cal_address + 4) {
        return 0xFF; // Default calibration
    }

    if (address == desc_.ch0res_address) {
        ch0res_latch_ = ch0res_;
        ch0res_latch_valid_ = true;
        return static_cast<u8>(ch0res_);
    }
    if (desc_.ch0res_address && address == desc_.ch0res_address + 1) {
        const u16 val = ch0res_latch_valid_ ? ch0res_latch_ : ch0res_;
        ch0res_latch_valid_ = false;
        return static_cast<u8>(val >> 8);
    }

    if (address == desc_.cmp_address) return static_cast<u8>(cmp_);
    if (desc_.cmp_address && address == desc_.cmp_address + 1) return static_cast<u8>(cmp_ >> 8);

    return 0;
}

void XmegaAdc::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        ctrla_ = value;
    } else if (address == desc_.ctrlb_address) {
        ctrlb_ = value;
    } else if (ch0_ctrl_address() && address == ch0_ctrl_address()) {
        ch0_ctrl_ = value;
    } else if (address == desc_.muxctrl_address) {
        muxctrl_ = value;
    } else if (address == desc_.refctrl_address) {
        refctrl_ = value;
    } else if (address == desc_.ch_intctrl_address) {
        ch_intctrl_ = value;
        update_interrupt_state();
    } else if (address == desc_.evctrl_address) {
        evctrl_ = value;
    } else if (address == desc_.prescaler_address) {
        prescaler_ = value & 0x07U;
    } else if (address == desc_.temp_address) {
        temp_ = value;
    } else if (address == desc_.sampctrl_address) {
        sampctrl_ = value;
    } else if (address == desc_.cmp_address) {
        cmp_ = (cmp_ & 0xFF00) | value;
    } else if (desc_.cmp_address && address == desc_.cmp_address + 1) {
        cmp_ = static_cast<u16>((static_cast<u16>(value) << 8) | (cmp_ & 0x00FF));
    }

    // INTFLAGS write: write-1-to-clear at intflags_address
    if (address == desc_.intflags_address || (desc_.ctrla_address && address == desc_.ctrla_address + 6)) {
        intflags_ &= ~value;
        update_interrupt_state();
    }

    // CTRLA: CH0START bit (bit 2, 0x04) starts conversion on CH0 (ATxmega silicon)
    // CH0.CTRL: START bit (bit 7, 0x80) also starts conversion on CH0
    if (address == desc_.ctrla_address && (value & 0x04U) && is_enabled()) {
        start_conversion();
    } else if (ch0_ctrl_address() && address == ch0_ctrl_address() && (value & 0x80U) && is_enabled()) {
        start_conversion();
    }
}

bool XmegaAdc::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if ((intflags_ & 0x01U) && ch0_int_enabled()) { // CH0IF gated by CH0.INTCTRL.INTLVL
        request.vector_index = desc_.vector_index;
        return true;
    }
    return false;
}

bool XmegaAdc::consume_interrupt_request(InterruptRequest& request) noexcept {
    if (pending_interrupt_request(request)) {
        intflags_ &= ~0x01U;
        update_interrupt_state();
        return true;
    }
    return false;
}

void XmegaAdc::update_interrupt_state() noexcept {
    const bool pending = ch0_int_enabled() && ((intflags_ & 0x01U) != 0U);
    set_interrupt_pending(pending);
}

} // namespace vioavr::core
