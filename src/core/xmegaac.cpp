#include "vioavr/core/xmegaac.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include <algorithm>

namespace vioavr::core {

XmegaAc::XmegaAc(const XmegaAcDescriptor& desc) noexcept : desc_(desc) {
    u16 start = desc_.ac0ctrl_address;
    u16 end = desc_.status_address;
    if (start != 0 && end >= start) {
        ranges_[0] = {start, end};
    }
}

void XmegaAc::reset() noexcept {
    comps_[0] = {};
    comps_[1] = {};
    ctrla_ = 0;
    ctrlb_ = 0;
    winctrl_ = 0;
    status_ = 0;
    prev_comp_out_[0] = false;
    prev_comp_out_[1] = false;
    prev_wstate_ = 0;
    update_interrupt_state();
}

double XmegaAc::comp_input_positive(const CompRegs& regs) const noexcept {
    if (!signal_bank_) return 0.0;
    u8 muxpos = (regs.mux >> 3) & 0x07U;
    return signal_bank_->voltage(muxpos);
}

double XmegaAc::comp_input_negative(const CompRegs& regs) const noexcept {
    u8 muxneg = regs.mux & 0x07U;
    if (muxneg == 0x05U) {
        // ATxmega CTRLB.SCALEFAC[5:0]: V_scaler = Vcc * (SCALEFAC + 1) / 64
        const double base_vcc = (vcc_ > 0.0) ? vcc_ : 3.3;
        return base_vcc * (static_cast<double>((ctrlb_ & 0x3FU) + 1U) / 64.0);
    }
    if (!signal_bank_) return 0.0;
    return signal_bank_->voltage(8 + muxneg);
}

void XmegaAc::evaluate(u8 comp_index) noexcept {
    CompRegs& regs = comps_[comp_index];
    if (!(regs.ctrl & 0x01U)) return;
    if (!(ctrla_ & 0x01U)) return;

    bool old_out = prev_comp_out_[comp_index];
    double vp = comp_input_positive(regs);
    double vn = comp_input_negative(regs);
    u8 hys = (regs.ctrl >> 5) & 0x03U;
    double hyst_v = 0.0;
    if (hys == 1) hyst_v = 0.010;
    else if (hys == 2) hyst_v = 0.050;

    bool new_out;
    if (hyst_v > 0.0) {
        if (old_out)
            new_out = (vp > vn - hyst_v);
        else
            new_out = (vp > vn + hyst_v);
    } else {
        new_out = (vp > vn);
    }

    const u8 state_bit = static_cast<u8>(0x10U << comp_index);
    if (new_out)
        status_ |= state_bit;
    else
        status_ &= static_cast<u8>(~state_bit);

    prev_comp_out_[comp_index] = new_out;

    if (new_out == old_out) return;

    // ATxmega INTMODE[1:0]: 0=BOTHEDGES, 1=Reserved, 2=FALLING, 3=RISING
    u8 intmode = (regs.ctrl >> 1) & 0x03U;
    bool trigger = false;
    switch (intmode) {
        case 0: trigger = true; break;
        case 1: trigger = false; break;
        case 2: trigger = !new_out; break;
        case 3: trigger = new_out; break;
    }

    u8 intsel = (regs.ctrl >> 3) & 0x03U;
    if (trigger && intsel != 0) {
        status_ |= static_cast<u8>(0x01U << comp_index);
    }
}

void XmegaAc::update_window() noexcept {
    // ATxmega WINCTRL: WEN=bit 4 (0x10), WINTMODE=bits [3:2], WINTLVL=bits [1:0]
    if (!(winctrl_ & 0x10U)) return;

    bool ac0_out = prev_comp_out_[0];
    bool ac1_out = prev_comp_out_[1];
    u8 wstate = (ac1_out ? 2U : 0U) | (ac0_out ? 1U : 0U);

    // ATxmega AU Manual §29.8.6: WSTATE[1:0] lives in bits 7:6 (0xC0),
    // separate from AC0STATE (0x10) and AC1STATE (0x20).
    status_ &= static_cast<u8>(~0xC0U);
    if (wstate == 0U)
        status_ |= 0x80U; // BELOW
    else if (wstate == 1U)
        status_ |= 0x40U; // INSIDE
    // wstate >= 2: ABOVE (0x00U)

    if (wstate == prev_wstate_) return;
    prev_wstate_ = wstate;

    // XMEGA AU Manual Section 27.9.4: WINTMODE[1:0] = 0:ABOVE, 1:INSIDE, 2:BELOW, 3:OUTSIDE
    u8 wintmode = (winctrl_ >> 2) & 0x03U;
    bool trigger = false;
    switch (wintmode) {
        case 0: trigger = (wstate >= 2U); break; // ABOVE (wstate == 2 or 3)
        case 1: trigger = (wstate == 1U); break; // INSIDE
        case 2: trigger = (wstate == 0U); break; // BELOW
        case 3: trigger = (wstate != 1U); break; // OUTSIDE (wstate == 0, 2, or 3)
    }

    if (trigger) {
        status_ |= 0x04U; // WIF
    }
}

void XmegaAc::tick(u64) noexcept {
    if (!(ctrla_ & 0x01U)) return;

    evaluate(0);
    evaluate(1);
    update_window();
    update_interrupt_state();
}

u8 XmegaAc::read(u16 address) noexcept {
    if (address == desc_.ac0ctrl_address) return comps_[0].ctrl;
    if (address == desc_.ac1ctrl_address) return comps_[1].ctrl;
    if (address == desc_.ac0mux_address) return comps_[0].mux;
    if (address == desc_.ac1mux_address) return comps_[1].mux;
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.ctrlb_address) return ctrlb_;
    if (address == desc_.winctrl_address) return winctrl_;
    if (address == desc_.status_address) return status_;
    return 0;
}

void XmegaAc::write(u16 address, u8 value) noexcept {
    if (address == desc_.ac0ctrl_address) {
        comps_[0].ctrl = value;
    } else if (address == desc_.ac1ctrl_address) {
        comps_[1].ctrl = value;
    } else if (address == desc_.ac0mux_address) {
        comps_[0].mux = value;
    } else if (address == desc_.ac1mux_address) {
        comps_[1].mux = value;
    } else if (address == desc_.ctrla_address) {
        ctrla_ = value & 0x03U;
    } else if (address == desc_.ctrlb_address) {
        ctrlb_ = value & 0x3FU;
    } else if (address == desc_.winctrl_address) {
        winctrl_ = value & 0x1FU;
    } else if (address == desc_.status_address && desc_.status_address != 0U) {
        // AC0IF (bit 0), AC1IF (bit 1), WIF (bit 2) are write-1-to-clear.
        status_ &= static_cast<u8>(~(value & 0x07U));
        update_interrupt_state();
    }
}

bool XmegaAc::pending_interrupt_request(InterruptRequest& request) const noexcept {
    const bool ac0_en = ((comps_[0].ctrl >> 3) & 0x03U) != 0U;
    const bool ac1_en = ((comps_[1].ctrl >> 3) & 0x03U) != 0U;
    const bool win_en = (winctrl_ & 0x03U) != 0U;
    if (((status_ & 0x01U) != 0U && ac0_en) ||
        ((status_ & 0x02U) != 0U && ac1_en) ||
        ((status_ & 0x04U) != 0U && win_en)) {
        request.vector_index = desc_.vector_index;
        return true;
    }
    return false;
}

bool XmegaAc::consume_interrupt_request(InterruptRequest& request) noexcept {
    const bool ac0_en = ((comps_[0].ctrl >> 3) & 0x03U) != 0U;
    const bool ac1_en = ((comps_[1].ctrl >> 3) & 0x03U) != 0U;
    const bool win_en = (winctrl_ & 0x03U) != 0U;
    u8 clear_bit = 0U;
    if ((status_ & 0x01U) != 0U && ac0_en) {
        clear_bit = 0x01U;
    } else if ((status_ & 0x02U) != 0U && ac1_en) {
        clear_bit = 0x02U;
    } else if ((status_ & 0x04U) != 0U && win_en) {
        clear_bit = 0x04U;
    }
    if (clear_bit != 0U) {
        request.vector_index = desc_.vector_index;
        status_ &= static_cast<u8>(~clear_bit);
        update_interrupt_state();
        return true;
    }
    return false;
}

void XmegaAc::update_interrupt_state() noexcept {
    InterruptRequest req{};
    set_interrupt_pending(pending_interrupt_request(req));
}

} // namespace vioavr::core
