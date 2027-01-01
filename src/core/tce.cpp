#include "vioavr/core/tce.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/wex.hpp"
#include <algorithm>

namespace vioavr::core {

Tce::Tce(std::string name, const TceDescriptor& desc) noexcept
    : name_(std::move(name)), desc_(desc) {
    std::array<u16, 36> addrs{};
    size_t n = 0;
    auto push_addr = [&](u16 addr) {
        if (addr != 0 && n < addrs.size()) addrs[n++] = addr;
    };
    auto push_reg16 = [&](u16 addr) {
        if (addr != 0) {
            push_addr(addr);
            if (addr < 0xFFFFU) push_addr(static_cast<u16>(addr + 1U));
        }
    };
    push_addr(desc_.ctrla_address);
    push_addr(desc_.ctrlb_address);
    push_addr(desc_.ctrlc_address);
    push_addr(desc_.ctrleclr_address);
    push_addr(desc_.ctrleset_address);
    push_addr(desc_.ctrlfclr_address);
    push_addr(desc_.ctrlfset_address);
    push_addr(desc_.evgenctrl_address);
    push_addr(desc_.evctrl_address);
    push_addr(desc_.intctrl_address);
    push_addr(desc_.intflags_address);
    push_addr(desc_.dbgctrl_address);
    push_addr(desc_.temp_address);
    push_reg16(desc_.tcnt_address);
    push_reg16(desc_.period_address);
    push_reg16(desc_.cmp0_address);
    push_reg16(desc_.cmp1_address);
    push_reg16(desc_.cmp2_address);
    push_reg16(desc_.perbuf_address);
    push_reg16(desc_.cmp0buf_address);
    push_reg16(desc_.cmp1buf_address);
    push_reg16(desc_.cmp2buf_address);

    std::sort(addrs.begin(), addrs.begin() + static_cast<std::ptrdiff_t>(n));
    size_t ri = 0;
    for (size_t i = 0; i < n; ++i) {
        const u16 a = addrs[i];
        if (ri > 0 && a <= ranges_[ri - 1].end) continue;
        if (ri > 0 && a == static_cast<u16>(ranges_[ri - 1].end + 1U)) {
            ranges_[ri - 1].end = a;
        } else if (ri < ranges_.size()) {
            ranges_[ri++] = {a, a};
        }
    }
    for (; ri < ranges_.size(); ++ri) ranges_[ri] = {0, 0};
}

std::span<const AddressRange> Tce::mapped_ranges() const noexcept {
    if (desc_.ctrla_address == 0) return {};
    size_t count = 0;
    for (auto& r : ranges_) { if (r.begin == 0 && r.end == 0) break; ++count; }
    return {ranges_.data(), count};
}

void Tce::reset() noexcept {
    ctrla_ = 0;
    ctrlb_ = 0;
    ctrlc_ = 0;
    ctrle_ = 0;
    ctrlf_ = 0;
    evgenctrl_ = 0;
    evctrl_ = 0;
    intctrl_ = 0;
    intflags_ = 0;
    dbgctrl_ = 0;
    temp_ = 0;
    tcnt_ = 0;
    per_ = 0xFFFF;
    cmp0_ = 0;
    cmp1_ = 0;
    cmp2_ = 0;
    per_buf_ = 0;
    cmp0_buf_ = 0;
    cmp1_buf_ = 0;
    cmp2_buf_ = 0;
    per_buf_valid_ = false;
    cmp0_buf_valid_ = false;
    cmp1_buf_valid_ = false;
    cmp2_buf_valid_ = false;
    prescaler_counter_ = 0;
    prescaler_limit_ = 1;
    counting_up_ = true;
    last_event_level_ = false;
    wo_states_[0] = false;
    wo_states_[1] = false;
    wo_states_[2] = false;
    update_interrupt_state();
    update_active_state();
}

u8 Tce::reg_offset(u16 address) const noexcept {
    return static_cast<u8>(address - desc_.ctrla_address);
}

bool Tce::is_enabled() const noexcept {
    return (ctrla_ & 0x01) != 0;
}

u8 Tce::get_prescaler() const noexcept {
    return (ctrla_ >> 1) & 0x07;
}

u8 Tce::get_wg_mode() const noexcept {
    return ctrlb_ & 0x07;
}

void Tce::set_event_system(EventSystem* evsys) noexcept {
    evsys_ = evsys;
    if (evsys_ && desc_.user_event_address != 0) {
        u16 base = evsys_->users_base();
        if (desc_.user_event_address >= base) {
            u8 idx = static_cast<u8>(desc_.user_event_address - base);
            evsys_->register_user_callback(idx, [this](bool level) {
                on_event(level);
            });
        }
    }
}

void Tce::tick(u64 elapsed_cycles) noexcept {
    if (elapsed_cycles == 0 || !is_enabled()) return;

    bool event_counting = (evctrl_ & 0x01) && ((evctrl_ >> 1) & 0x07) == 0;
    if (event_counting) return;

    bool any_tick = false;
    for (u64 i = 0; i < elapsed_cycles; ++i) {
        ++prescaler_counter_;
        if (prescaler_counter_ >= prescaler_limit_) {
            prescaler_counter_ = 0;
            perform_tick();
            any_tick = true;
        }
    }
    if (any_tick) update_interrupt_state();
}

void Tce::perform_tick() noexcept {
    u8 wg_mode = get_wg_mode();
    bool update_cond = false;
    bool ovf_triggered = false;

    bool matches_handled = false;
    if (wg_mode == 5 || wg_mode == 6 || wg_mode == 7) {
        if (counting_up_) {
            ++tcnt_;
            if (tcnt_ >= per_) {
                tcnt_ = per_;
                counting_up_ = false;
                update_cond = true;
                if (wg_mode == 5 || wg_mode == 6) {
                    intflags_ |= 0x01; // DSTOP and DSBOTH set OVF at TOP
                    ovf_triggered = true;
                }
            }
        } else {
            if (tcnt_ > 0) --tcnt_;
            if (tcnt_ == 0) {
                counting_up_ = true;
                update_cond = true;
                if (wg_mode == 6 || wg_mode == 7) {
                    intflags_ |= 0x01; // DSBOTH and DSBOTTOM set OVF at BOTTOM
                    ovf_triggered = true;
                }
            }
        }
    } else if (wg_mode == 1) {
        ++tcnt_;
        if (tcnt_ >= cmp0_) {
            handle_matches();
            matches_handled = true;
            tcnt_ = 0;
            update_cond = true;
            intflags_ |= 0x01;
            ovf_triggered = true;
        }
    } else {
        ++tcnt_;
        if (tcnt_ >= per_) {
            handle_matches();
            matches_handled = true;
            tcnt_ = 0;
            update_cond = true;
            intflags_ |= 0x01;
            ovf_triggered = true;
        }
    }

    if (!matches_handled) {
        handle_matches();
    }

    if (update_cond) {
        const bool at_bottom = counting_up_;
        if (ovf_triggered && evsys_ && desc_.ovf_generator_id != 0) {
            evsys_->trigger_event(desc_.ovf_generator_id);
        }
        if (at_bottom && !(ctrle_ & 0x02)) {
            if (per_buf_valid_) { per_ = per_buf_; per_buf_valid_ = false; ctrlf_ &= ~0x01; }
            if (cmp0_buf_valid_) { cmp0_ = cmp0_buf_; cmp0_buf_valid_ = false; ctrlf_ &= ~0x02; }
            if (cmp1_buf_valid_) { cmp1_ = cmp1_buf_; cmp1_buf_valid_ = false; ctrlf_ &= ~0x04; }
            if (cmp2_buf_valid_) { cmp2_ = cmp2_buf_; cmp2_buf_valid_ = false; ctrlf_ &= ~0x08; }
            if (wex_companion_) wex_companion_->on_update();
        }
    }

    update_outputs();
}

void Tce::handle_matches() noexcept {
    const bool frq = (get_wg_mode() == 1U);
    if (tcnt_ == cmp0_) {
        intflags_ |= 0x10;
        if (frq) wo_states_[0] = !wo_states_[0];
        if (evsys_ && (evgenctrl_ & 0x10) && desc_.cmp0_generator_id != 0) {
            evsys_->trigger_event(desc_.cmp0_generator_id);
        }
    }
    if (tcnt_ == cmp1_) {
        intflags_ |= 0x20;
        if (frq) wo_states_[1] = !wo_states_[1];
        if (evsys_ && (evgenctrl_ & 0x20) && desc_.cmp1_generator_id != 0) {
            evsys_->trigger_event(desc_.cmp1_generator_id);
        }
    }
    if (tcnt_ == cmp2_) {
        intflags_ |= 0x40;
        if (frq) wo_states_[2] = !wo_states_[2];
        if (evsys_ && (evgenctrl_ & 0x40) && desc_.cmp2_generator_id != 0) {
            evsys_->trigger_event(desc_.cmp2_generator_id);
        }
    }
}

void Tce::handle_cmd(u8 cmd) noexcept {
    switch (cmd) {
        case 1: { // UPDATE
            if (!(ctrle_ & 0x02)) {
                if (per_buf_valid_) { per_ = per_buf_; per_buf_valid_ = false; ctrlf_ &= ~0x01; }
                if (cmp0_buf_valid_) { cmp0_ = cmp0_buf_; cmp0_buf_valid_ = false; ctrlf_ &= ~0x02; }
                if (cmp1_buf_valid_) { cmp1_ = cmp1_buf_; cmp1_buf_valid_ = false; ctrlf_ &= ~0x04; }
                if (cmp2_buf_valid_) { cmp2_ = cmp2_buf_; cmp2_buf_valid_ = false; ctrlf_ &= ~0x08; }
                if (wex_companion_) wex_companion_->on_update();
            }
            break;
        }
        case 2: // RESTART (does not clear INTFLAGS; resets prescaler)
            tcnt_ = 0;
            counting_up_ = true;
            prescaler_counter_ = 0;
            if (!(ctrle_ & 0x02)) {
                if (per_buf_valid_) { per_ = per_buf_; per_buf_valid_ = false; ctrlf_ &= ~0x01; }
                if (cmp0_buf_valid_) { cmp0_ = cmp0_buf_; cmp0_buf_valid_ = false; ctrlf_ &= ~0x02; }
                if (cmp1_buf_valid_) { cmp1_ = cmp1_buf_; cmp1_buf_valid_ = false; ctrlf_ &= ~0x04; }
                if (cmp2_buf_valid_) { cmp2_ = cmp2_buf_; cmp2_buf_valid_ = false; ctrlf_ &= ~0x08; }
                if (wex_companion_) wex_companion_->on_update();
            }
            update_outputs();
            break;
        case 3: // RESET
            reset();
            break;
        default: break;
    }
}

void Tce::update_prescaler() noexcept {
    static const u64 presc_table[] = {1, 2, 4, 8, 16, 64, 256, 1024};
    prescaler_limit_ = presc_table[get_prescaler()];
}

void Tce::update_outputs() noexcept {
    if (!port_mux_) return;
    // We drive via PortMux similar to TCA WO outputs
    // TCE has 3 WO channels (WO0 = CMP0, WO1 = CMP1, WO2 = CMP2)
    if (wex_companion_) {
        for (u8 i = 0; i < 3; ++i) {
            const bool en = (ctrlb_ & static_cast<u8>(0x10U << i)) != 0U;
            const bool raw_wo = get_wo_level(i);
            wex_companion_->set_wo_level(i, raw_wo);
            const bool out = wex_companion_->get_output_level(i, raw_wo);
            port_mux_->drive_tce0_wo(i, out, en);
        }
        return;
    }
    bool wo0_en = (ctrlb_ & 0x10) != 0;
    bool wo1_en = (ctrlb_ & 0x20) != 0;
    bool wo2_en = (ctrlb_ & 0x40) != 0;
    port_mux_->drive_tce0_wo(0, get_wo_level(0), wo0_en);
    port_mux_->drive_tce0_wo(1, get_wo_level(1), wo1_en);
    port_mux_->drive_tce0_wo(2, get_wo_level(2), wo2_en);
}

bool Tce::get_wo_level(u8 index) const noexcept {
    if (index >= 3) return false;
    u8 cmp_ov = (index == 0) ? 0x01 : (index == 1) ? 0x02 : 0x04;
    u8 cmp_pol = (index == 0) ? 0x10 : (index == 1) ? 0x20 : 0x40;
    if (ctrlc_ & cmp_ov) return (ctrlc_ & cmp_pol) != 0;

    u16 cmp_val = (index == 0) ? cmp0_ : (index == 1) ? cmp1_ : cmp2_;
    u8 wg_mode = get_wg_mode();
    if (wg_mode == 1) {
        return wo_states_[index];
    }
    bool level = tcnt_ < cmp_val;
    if (ctrlc_ & cmp_pol) level = !level;
    return level;
}

bool Tce::pending_interrupt_request(InterruptRequest& request) const noexcept {
    u8 pending = intflags_ & intctrl_;
    if (pending & 0x01) {
        request.vector_index = desc_.ovf_vector_index;
        request.source_id = 0; return true;
    }
    if (pending & 0x10) {
        request.vector_index = desc_.cmp0_vector_index;
        request.source_id = 0; return true;
    }
    if (pending & 0x20) {
        request.vector_index = desc_.cmp1_vector_index;
        request.source_id = 0; return true;
    }
    if (pending & 0x40) {
        request.vector_index = desc_.cmp2_vector_index;
        request.source_id = 0; return true;
    }
    return false;
}

bool Tce::consume_interrupt_request(InterruptRequest& request) noexcept {
    // AVR8X INTFLAGS are W1C only; do not auto-clear on vectoring.
    return pending_interrupt_request(request);
}

void Tce::on_event(bool level) noexcept {
    if ((evctrl_ & 0x01U) == 0U) return;
    if (level == last_event_level_) return;
    last_event_level_ = level;
    if (!level) return;

    u8 evact = (evctrl_ >> 1) & 0x07;

    switch (evact) {
        case 0: perform_tick(); break;
        case 1:
            tcnt_++;
            if (cmp0_ > 0 && tcnt_ >= cmp0_) {
                tcnt_ = 0;
                intflags_ |= 0x01;
                update_outputs();
            }
            break;
        case 2: break;
        case 3:
            tcnt_ = 0;
            break;
        default: break;
    }
}

void Tce::update_interrupt_state() noexcept {
    bool pending = (intflags_ & intctrl_) != 0;
    set_interrupt_pending(pending);
    if (pending && bus_) bus_->set_interrupts_dirty();
}

void Tce::update_active_state() noexcept {
    if (bus_) bus_->set_peripheral_active(this, is_enabled());
}

void Tce::on_routing_changed() noexcept {
    update_outputs();
}

u8 Tce::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.ctrlb_address) return ctrlb_;
    if (address == desc_.ctrlc_address) return ctrlc_;
    if (address == desc_.ctrleclr_address || address == desc_.ctrleset_address) return ctrle_ & 0x03;
    if (address == desc_.ctrlfclr_address || address == desc_.ctrlfset_address) return ctrlf_;
    if (address == desc_.evgenctrl_address) return evgenctrl_;
    if (address == desc_.evctrl_address) return evctrl_;
    if (address == desc_.intctrl_address) return intctrl_;
    if (address == desc_.intflags_address) return intflags_;
    if (address == desc_.dbgctrl_address) return dbgctrl_;

    // 16-bit registers via TEMP (reading high byte returns TEMP without clearing it)
    if (address == desc_.tcnt_address) { temp_ = static_cast<u8>(tcnt_ >> 8); return tcnt_ & 0xFF; }
    if (address == desc_.tcnt_address + 1) return temp_;

    if (address == desc_.period_address) { temp_ = static_cast<u8>(per_ >> 8); return per_ & 0xFF; }
    if (address == desc_.period_address + 1) return temp_;

    if (address == desc_.cmp0_address) { temp_ = static_cast<u8>(cmp0_ >> 8); return cmp0_ & 0xFF; }
    if (address == desc_.cmp0_address + 1) return temp_;

    if (address == desc_.cmp1_address) { temp_ = static_cast<u8>(cmp1_ >> 8); return cmp1_ & 0xFF; }
    if (address == desc_.cmp1_address + 1) return temp_;

    if (address == desc_.cmp2_address) { temp_ = static_cast<u8>(cmp2_ >> 8); return cmp2_ & 0xFF; }
    if (address == desc_.cmp2_address + 1) return temp_;

    if (address == desc_.perbuf_address) { temp_ = static_cast<u8>(per_buf_ >> 8); return per_buf_ & 0xFF; }
    if (address == desc_.perbuf_address + 1) return temp_;

    if (address == desc_.cmp0buf_address) { temp_ = static_cast<u8>(cmp0_buf_ >> 8); return cmp0_buf_ & 0xFF; }
    if (address == desc_.cmp0buf_address + 1) return temp_;

    if (address == desc_.cmp1buf_address) { temp_ = static_cast<u8>(cmp1_buf_ >> 8); return cmp1_buf_ & 0xFF; }
    if (address == desc_.cmp1buf_address + 1) return temp_;

    if (address == desc_.cmp2buf_address) { temp_ = static_cast<u8>(cmp2_buf_ >> 8); return cmp2_buf_ & 0xFF; }
    if (address == desc_.cmp2buf_address + 1) return temp_;

    if (address == desc_.temp_address) return temp_;
    return 0;
}

void Tce::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        ctrla_ = value & 0x8F;
        update_prescaler();
        update_active_state();
        update_interrupt_state();
    }
    else if (address == desc_.ctrlb_address) {
        ctrlb_ = value & 0x7F;
        update_outputs();
    }
    else if (address == desc_.ctrlc_address) {
        ctrlc_ = value & 0x77;
        update_outputs();
    }
    else if (address == desc_.ctrleclr_address) {
        if (value & 0x01) ctrle_ &= ~0x01;
        if (value & 0x02) ctrle_ &= ~0x02;
    }
    else if (address == desc_.ctrleset_address) {
        if (value & 0x01) ctrle_ |= 0x01;
        if (value & 0x02) ctrle_ |= 0x02;
        const u8 cmd = (value >> 2) & 0x03;
        if (cmd != 0U) handle_cmd(cmd);
    }
    else if (address == desc_.ctrlfclr_address) {
        ctrlf_ = static_cast<u8>((ctrlf_ & static_cast<u8>(~value)) & 0x0FU);
        per_buf_valid_ = (ctrlf_ & 0x01U) != 0U;
        cmp0_buf_valid_ = (ctrlf_ & 0x02U) != 0U;
        cmp1_buf_valid_ = (ctrlf_ & 0x04U) != 0U;
        cmp2_buf_valid_ = (ctrlf_ & 0x08U) != 0U;
    }
    else if (address == desc_.ctrlfset_address) {
        ctrlf_ = static_cast<u8>((ctrlf_ | value) & 0x0FU);
        per_buf_valid_ = (ctrlf_ & 0x01U) != 0U;
        cmp0_buf_valid_ = (ctrlf_ & 0x02U) != 0U;
        cmp1_buf_valid_ = (ctrlf_ & 0x04U) != 0U;
        cmp2_buf_valid_ = (ctrlf_ & 0x08U) != 0U;
    }
    else if (address == desc_.evgenctrl_address) evgenctrl_ = value & 0x70;
    else if (address == desc_.evctrl_address) evctrl_ = value;
    else if (address == desc_.intctrl_address) { intctrl_ = value; update_interrupt_state(); }
    else if (address == desc_.intflags_address) { intflags_ &= ~value; update_interrupt_state(); }
    else if (address == desc_.dbgctrl_address) dbgctrl_ = value & 0x01;
    // 16-bit registers via TEMP (low byte writes TEMP, high byte commits atomically)
    else if (address == desc_.tcnt_address) { temp_ = value; }
    else if (address == desc_.tcnt_address + 1) { tcnt_ = (static_cast<u16>(value) << 8) | temp_; }
    else if (address == desc_.period_address) { temp_ = value; }
    else if (address == desc_.period_address + 1) { per_ = (static_cast<u16>(value) << 8) | temp_; }
    else if (address == desc_.cmp0_address) { temp_ = value; }
    else if (address == desc_.cmp0_address + 1) { cmp0_ = (static_cast<u16>(value) << 8) | temp_; }
    else if (address == desc_.cmp1_address) { temp_ = value; }
    else if (address == desc_.cmp1_address + 1) { cmp1_ = (static_cast<u16>(value) << 8) | temp_; }
    else if (address == desc_.cmp2_address) { temp_ = value; }
    else if (address == desc_.cmp2_address + 1) { cmp2_ = (static_cast<u16>(value) << 8) | temp_; }
    else if (address == desc_.perbuf_address) { temp_ = value; }
    else if (address == desc_.perbuf_address + 1) { per_buf_ = (static_cast<u16>(value) << 8) | temp_; per_buf_valid_ = true; ctrlf_ |= 0x01; }
    else if (address == desc_.cmp0buf_address) { temp_ = value; }
    else if (address == desc_.cmp0buf_address + 1) { cmp0_buf_ = (static_cast<u16>(value) << 8) | temp_; cmp0_buf_valid_ = true; ctrlf_ |= 0x02; }
    else if (address == desc_.cmp1buf_address) { temp_ = value; }
    else if (address == desc_.cmp1buf_address + 1) { cmp1_buf_ = (static_cast<u16>(value) << 8) | temp_; cmp1_buf_valid_ = true; ctrlf_ |= 0x04; }
    else if (address == desc_.cmp2buf_address) { temp_ = value; }
    else if (address == desc_.cmp2buf_address + 1) { cmp2_buf_ = (static_cast<u16>(value) << 8) | temp_; cmp2_buf_valid_ = true; ctrlf_ |= 0x08; }
    else if (address == desc_.temp_address) temp_ = value;
}

} // namespace vioavr::core
