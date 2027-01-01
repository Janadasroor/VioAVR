#include "vioavr/core/opamp.hpp"
#include "vioavr/core/analog_signal_bank.hpp"

namespace vioavr::core {

static double opamp_gain_from_resmux(u8 resmux) noexcept {
    // AVR DB OPAMP_OPxRESMUX.MUXWIP[2:0] (bits 7:5) resistor ladder ratio (R1+R2)/R1
    const u8 wip = (resmux >> 5U) & 0x07U;
    switch (wip) {
        case 0: return 16.0 / 15.0; // WIP0: R1=15R, R2=1R
        case 1: return 8.0 / 7.0;   // WIP1: R1=14R, R2=2R
        case 2: return 4.0 / 3.0;   // WIP2: R1=12R, R2=4R
        case 3: return 2.0;         // WIP3: R1=8R,  R2=8R
        case 4: return 8.0 / 3.0;   // WIP4: R1=6R,  R2=10R
        case 5: return 4.0;         // WIP5: R1=4R,  R2=12R
        case 6: return 8.0;         // WIP6: R1=2R,  R2=14R
        case 7: return 16.0;        // WIP7: R1=1R,  R2=15R (max tap)
        default: return 1.0;
    }
}

Opamp::Opamp(const OpampDescriptor& desc, u8 instance_index) noexcept
    : name_("OPAMP" + std::to_string(instance_index)),
      desc_(desc), instance_index_(instance_index)
{
    if (desc_.ctrla_address != 0U && desc_.muxctrl_address >= desc_.ctrla_address) {
        ranges_[0] = {desc_.ctrla_address, desc_.muxctrl_address};
    }
}

std::span<const AddressRange> Opamp::mapped_ranges() const noexcept {
    return {ranges_.data(), (ranges_[0].begin != 0U || ranges_[0].end != 0U) ? 1U : 0U};
}

void Opamp::reset() noexcept {
    ctrla_ = 0;
    ctrlb_ = 0;
    resctrl_ = 0;
    muxctrl_ = 0;
    vout_ = 0.0;
}

void Opamp::evaluate() {
    if (!is_enabled()) {
        vout_ = 0.0;
        if (signal_bank_) {
            signal_bank_->set_voltage(96 + instance_index_, 0.0);
        }
        return;
    }

    double vpos = 0.0, vneg = 0.0;
    bool output_feedback = false;
    if (signal_bank_) {
        const u8 muxpos = muxctrl_ & 0x07U;
        const u8 muxneg = (muxctrl_ >> 4U) & 0x07U;
        if (muxctrl_ != 0U) {
            vpos = signal_bank_->voltage(muxpos);
            if (muxneg == 0x07U) {
                output_feedback = true;
            } else {
                vneg = signal_bank_->voltage(8U + muxneg);
            }
        } else {
            if (desc_.pos_pin_address != 0) {
                u8 port_idx = static_cast<u8>((desc_.pos_pin_address > 0x400U) ? ((desc_.pos_pin_address - 0x400U) / 0x20U) : 0U);
                vpos = signal_bank_->voltage(static_cast<u8>(port_idx * 8U + desc_.pos_pin_bit));
            }
            if (desc_.neg_pin_address != 0) {
                u8 port_idx = static_cast<u8>((desc_.neg_pin_address > 0x400U) ? ((desc_.neg_pin_address - 0x400U) / 0x20U) : 0U);
                vneg = signal_bank_->voltage(static_cast<u8>(port_idx * 8U + desc_.neg_pin_bit));
            }
        }
    }

    double gain = opamp_gain_from_resmux(resctrl_);
    if (output_feedback) {
        // Closed-loop solution of vout = gain * (vpos - vout) => vout = (gain / (1 + gain)) * vpos
        vout_ = (gain / (1.0 + gain)) * vpos;
    } else {
        vout_ = gain * (vpos - vneg);
    }
    if (vout_ < 0.0) vout_ = 0.0;
    if (vout_ > vdd_) vout_ = vdd_;

    if (signal_bank_) {
        signal_bank_->set_voltage(96 + instance_index_, vout_);
    }
}

void Opamp::tick(u64) noexcept {
    evaluate();
}

u8 Opamp::read(u16 address) noexcept {
    if (desc_.ctrla_address != 0U && address == desc_.ctrla_address) return ctrla_;
    if (desc_.ctrlb_address != 0U && address == desc_.ctrlb_address) return ctrlb_;
    if (desc_.resctrl_address != 0U && address == desc_.resctrl_address) return resctrl_;
    if (desc_.muxctrl_address != 0U && address == desc_.muxctrl_address) return muxctrl_;
    return 0;
}

void Opamp::write(u16 address, u8 value) noexcept {
    if (desc_.ctrla_address != 0U && address == desc_.ctrla_address) ctrla_ = value;
    else if (desc_.ctrlb_address != 0U && address == desc_.ctrlb_address) ctrlb_ = value;
    else if (desc_.resctrl_address != 0U && address == desc_.resctrl_address) resctrl_ = value;
    else if (desc_.muxctrl_address != 0U && address == desc_.muxctrl_address) muxctrl_ = value;
}

} // namespace vioavr::core
