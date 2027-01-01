#include "vioavr/core/rtc.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/logger.hpp"
#include <algorithm>

namespace vioavr::core {

Rtc::Rtc(const RtcDescriptor& desc) : desc_(desc) {
    if (desc_.ctrla_address != 0U) {
        std::vector<u16> addrs = {
            desc_.ctrla_address, desc_.status_address, desc_.intctrl_address,
            desc_.intflags_address, desc_.temp_address, desc_.dbgctrl_address,
            desc_.clksel_address, desc_.calib_address,
            desc_.cnt_address, static_cast<u16>(desc_.cnt_address + 1),
            desc_.per_address, static_cast<u16>(desc_.per_address + 1),
            desc_.cmp_address, static_cast<u16>(desc_.cmp_address + 1),
            desc_.pitctrla_address, desc_.pitstatus_address,
            desc_.pitintctrl_address, desc_.pitintflags_address
        };
        std::sort(addrs.begin(), addrs.end());
        addrs.erase(std::unique(addrs.begin(), addrs.end()), addrs.end());
        
        size_t ri = 0;
        for (u16 addr : addrs) {
            if (addr == 0) continue;
            if (ri > 0 && addr == ranges_[ri-1].end + 1) {
                ranges_[ri-1].end = addr;
            } else if (ri < ranges_.size()) {
                ranges_[ri++] = {addr, addr};
            }
        }
    }
}

void Rtc::reset() noexcept {
    ctrla_ = 0; status_ = 0; intctrl_ = 0; intflags_ = 0;
    temp_ = 0; dbgctrl_ = 0; clksel_ = 0; calib_ = 0;
    cnt_ = 0; per_ = 0xFFFF; cmp_ = 0;
    pitctrla_ = 0; pitstatus_ = 0; pitintctrl_ = 0; pitintflags_ = 0;
    internal_ticks_ = 0;
    pit_ticks_ = 0;
    calib_accum_ = 0;
    sync_busy_cycles_ctrla_ = 0;
    sync_busy_cycles_per_ = 0;
    sync_busy_cycles_cmp_ = 0;
    sync_busy_cycles_cnt_ = 0;
    sync_busy_cycles_pit_ = 0;
    update_interrupt_state();
}


std::span<const AddressRange> Rtc::mapped_ranges() const noexcept {
    size_t count = 0;
    while (count < ranges_.size() && ranges_[count].begin != 0) count++;
    return {ranges_.data(), count};
}

u8 Rtc::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.status_address) return status_;
    if (address == desc_.intctrl_address) return intctrl_;
    if (address == desc_.intflags_address) return intflags_;
    if (address == desc_.clksel_address) return clksel_;
    if (address == desc_.calib_address) return calib_;
    if (address == desc_.temp_address) return temp_;

    // 16-bit Read: Low byte first latches High byte into TEMP
    if (address == desc_.cnt_address) {
        temp_ = static_cast<u8>((cnt_ >> 8U) & 0xFFU);
        return static_cast<u8>(cnt_ & 0xFFU);
    }
    if (address == desc_.cnt_address + 1) return temp_;
    
    if (address == desc_.per_address) {
        temp_ = static_cast<u8>((per_ >> 8U) & 0xFFU);
        return static_cast<u8>(per_ & 0xFFU);
    }
    if (address == desc_.per_address + 1) return temp_;

    if (address == desc_.cmp_address) {
        temp_ = static_cast<u8>((cmp_ >> 8U) & 0xFFU);
        return static_cast<u8>(cmp_ & 0xFFU);
    }
    if (address == desc_.cmp_address + 1) return temp_;

    if (address == desc_.pitctrla_address) return pitctrla_;
    if (address == desc_.pitstatus_address) return pitstatus_;
    if (address == desc_.dbgctrl_address) return dbgctrl_;
    if (address == desc_.pitintctrl_address) return pitintctrl_;
    if (address == desc_.pitintflags_address) return pitintflags_;

    return 0;
}


void Rtc::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        ctrla_ = value;
        status_ |= 0x01; // CTRLABUSY
        sync_busy_cycles_ctrla_ = 64;
    } else if (address == desc_.intctrl_address) {
        intctrl_ = value;
        update_interrupt_state();
    } else if (address == desc_.intflags_address) {
        intflags_ &= ~value;
        update_interrupt_state();
    } else if (address == desc_.temp_address) {
        temp_ = value;
    } else if (address == desc_.cnt_address) {
        // megaAVR-0 / AVR-Dx: 16-bit write stores LOW byte in TEMP, commits on HIGH byte.
        temp_ = value;
    } else if (address == desc_.cnt_address + 1) {
        cnt_ = (static_cast<u16>(value) << 8U) | temp_;
        status_ |= 0x02U; // CNTBUSY
        sync_busy_cycles_cnt_ = 64;
    } else if (address == desc_.per_address) {
        temp_ = value;
    } else if (address == desc_.per_address + 1) {
        per_ = (static_cast<u16>(value) << 8U) | temp_;
        status_ |= 0x04U; // PERBUSY
        sync_busy_cycles_per_ = 64;
    } else if (address == desc_.cmp_address) {
        temp_ = value;
    } else if (address == desc_.cmp_address + 1) {
        cmp_ = (static_cast<u16>(value) << 8U) | temp_;
        status_ |= 0x08; // CMPBUSY
        sync_busy_cycles_cmp_ = 64;

    } else if (address == desc_.pitctrla_address) {
        pitctrla_ = value;
        pitstatus_ |= 0x01; // CTRLBUSY
        sync_busy_cycles_pit_ = 64;
    } else if (address == desc_.clksel_address) {
        clksel_ = value;
    } else if (address == desc_.calib_address) {
        calib_ = value;
    } else if (address == desc_.dbgctrl_address) {
        dbgctrl_ = value;
    } else if (address == desc_.pitintctrl_address) {
        pitintctrl_ = value;
        update_interrupt_state();
    } else if (address == desc_.pitintflags_address) {
        pitintflags_ &= ~value;
        update_interrupt_state();
    }
}

void Rtc::tick(u64 elapsed_cycles) noexcept {
    if (elapsed_cycles == 0) return;

    auto advance_busy = [&](u32& timer, u8& reg, u8 bit) {
        if (timer > 0U) {
            if (elapsed_cycles >= timer) {
                timer = 0U;
                reg &= static_cast<u8>(~bit);
            } else {
                timer -= static_cast<u32>(elapsed_cycles);
            }
        }
    };

    advance_busy(sync_busy_cycles_ctrla_, status_, 0x01U);
    advance_busy(sync_busy_cycles_cnt_, status_, 0x02U);
    advance_busy(sync_busy_cycles_per_, status_, 0x04U);
    advance_busy(sync_busy_cycles_cmp_, status_, 0x08U);
    advance_busy(sync_busy_cycles_pit_, pitstatus_, 0x01U);

    if (!is_rtc_enabled() && !is_pit_enabled()) return;

    if (is_rtc_enabled()) {
        u16 div = get_prescaler();
        for (u64 i = 0; i < elapsed_cycles; ++i) {
            internal_ticks_++;
            if (internal_ticks_ >= div) {
                internal_ticks_ = 0;
                handle_rtc_tick();
            }
        }
    }

    if (is_pit_enabled()) {
        u32 period = get_pit_period();
        if (period > 0U) for (u64 i = 0; i < elapsed_cycles; ++i) {
            pit_ticks_++;
            if (pit_ticks_ >= period) {
                pit_ticks_ = 0;
                handle_pit_tick();
            }
        }
    }
}

void Rtc::tick_core() {
    const u16 old_cnt = cnt_;
    bool flag_changed = false;
    if (old_cnt == cmp_) {
        intflags_ |= 0x02;
        flag_changed = true;
        if (evsys_ && desc_.cmp_generator_id != 0)
            evsys_->trigger_event(desc_.cmp_generator_id);
    }
    if (old_cnt == per_) {
        cnt_ = 0;
        intflags_ |= 0x01;
        flag_changed = true;
        if (evsys_ && desc_.ovf_generator_id != 0)
            evsys_->trigger_event(desc_.ovf_generator_id);
    } else {
        cnt_++;
    }
    if (flag_changed) {
        update_interrupt_state();
    }
}

void Rtc::handle_rtc_tick() {
    u8 error = calib_ & 0x7FU;
    if (error > 0) {
        calib_accum_ += error;
        if (calib_accum_ >= (1U << 20)) {
            calib_accum_ -= (1U << 20);
            if (calib_ & 0x80U) {
                // Negative correction: skip this tick
                return;
            }
            // Positive correction: do one extra tick
            tick_core();
        }
    }
    tick_core();
}

void Rtc::handle_pit_tick() {
    pitintflags_ |= 0x01; // PIT
    update_interrupt_state();
}

u16 Rtc::get_prescaler() const noexcept {
    if (desc_.xmega_layout) {
        // XMEGA RTC.CTRL PRESCALER[2:0]: 0=OFF, 1..7 -> {1, 2, 8, 16, 64, 256, 1024}
        static constexpr u16 kXmegaDiv[8] = {1U, 1U, 2U, 8U, 16U, 64U, 256U, 1024U};
        return kXmegaDiv[ctrla_ & 0x07U];
    }
    // PRESCALER[3:0]: DIV1..DIV32768 for p=0..15 (datasheet RTC.CTRLA).
    // 1U<<15 = 32768 fits u16; no clamp needed.
    u8 p = (ctrla_ >> 3) & 0x0F;
    if (p == 0) return 1;
    return static_cast<u16>(1U << p);
}

u16 Rtc::get_pit_period() const noexcept {
    // megaAVR-0 / AVR-Dx RTC.PITCTRLA.PERIOD: 0x0 = OFF (returns 0),
    // 0x1..0xE = 2^(p+1) RTC clocks (4..32768). Clamp p=15 to p=14 (32768).
    u8 p = (pitctrla_ >> 3) & 0x0F;
    if (p == 0U) return 0U;
    if (p > 14U) p = 14U;
    return static_cast<u16>(1U << (p + 1U));
}

bool Rtc::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if (desc_.xmega_layout) {
        // XMEGA RTC.INTCTRL: bits [1:0]=OVFINTLVL, bits [3:2]=COMPINTLVL (0=OFF, 1=LO, 2=MED, 3=HI)
        // XMEGA RTC.INTFLAGS: bit 0=OVFIF (0x01), bit 1=COMPIF (0x02)
        const u8 ovf_lvl = static_cast<u8>(intctrl_ & 0x03U);
        const u8 cmp_lvl = static_cast<u8>((intctrl_ >> 2U) & 0x03U);
        for (u8 lvl = 3U; lvl >= 1U; --lvl) {
            if (ovf_lvl == lvl && (intflags_ & 0x01U) != 0U) {
                request.vector_index = desc_.ovf_vector_index;
                request.priority = lvl;
                return true;
            }
            if (cmp_lvl == lvl && (intflags_ & 0x02U) != 0U && desc_.pit_vector_index != 0U) {
                request.vector_index = desc_.pit_vector_index;
                request.priority = lvl;
                return true;
            }
        }
        return false;
    }
    if ((intflags_ & intctrl_) & 0x03) {
        request.vector_index = desc_.ovf_vector_index;
        return true;
    }
    if ((pitintflags_ & 0x01) && (pitintctrl_ & 0x01)) {
        request.vector_index = desc_.pit_vector_index;
        return true;
    }
    return false;
}

bool Rtc::consume_interrupt_request(InterruptRequest& request) noexcept {
    // INTFLAGS / PITINTFLAGS are sticky W1C — do not auto-clear on dispatch (RTC-01).
    return pending_interrupt_request(request);
}

void Rtc::update_interrupt_state() noexcept {
    InterruptRequest req;
    set_interrupt_pending(pending_interrupt_request(req));
}

} // namespace vioavr::core
