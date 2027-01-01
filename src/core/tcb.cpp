#include "vioavr/core/tcb.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/tca.hpp"
#include "vioavr/core/tce.hpp"
#include <algorithm>

namespace vioavr::core {

u8 Tcb::clksel_width() const noexcept {
    if (bus_ == nullptr) return 2U; // standalone unit tests use megaAVR-0 parts
    const NvmFamily family = nvm_family_for_name(bus_->device().name);
    return (family == NvmFamily::Dx || family == NvmFamily::Ex) ? 3U : 2U;
}

u8 Tcb::effective_clksel() const noexcept {
    const u8 mask = (clksel_width() == 3U) ? 0x07U : 0x03U;
    return (ctrla_ >> 1) & mask;
}

u32 Tcb::sibling_tca_divisor(const char* name) const noexcept {
    if (bus_ == nullptr || name == nullptr) return 0U;
    IoPeripheral* p = bus_->get_peripheral_by_name(name);
    if (p == nullptr) return 0U;
    if (auto* tca = dynamic_cast<Tca*>(p)) {
        if (tca->is_event_clocked()) {
            // CLK_TCA follows the event rate rather than the prescaled
            // clock, so this counter is clocked by on_cascade_clock()
            // instead of by tick(); the caller must not run the loop.
            return 0U;
        }
        const u64 d = tca->cascade_divisor();
        return (d > 0xFFFFFFFFULL) ? 0U : static_cast<u32>(d);
    }
    if (auto* tce = dynamic_cast<Tce*>(p)) {
        const u64 d = tce->cascade_divisor();
        return (d > 0xFFFFFFFFULL) ? 0U : static_cast<u32>(d);
    }
    return 0U;
}

bool Tcb::is_event_cascaded(const char* name) const noexcept {
    if (bus_ == nullptr || name == nullptr) return false;
    if (effective_clksel() != 2U) {
        // AVR-Dx only: CLKSEL = 3 selects TCA1 instead of TCA0/TCE0.
        const bool is_dx = nvm_family_for_name(bus_->device().name) == NvmFamily::Dx;
        if (!(is_dx && clksel_width() == 3U && effective_clksel() == 3U)) return false;
    }
    IoPeripheral* p = bus_->get_peripheral_by_name(name);
    if (p == nullptr) return false;
    auto* tca = dynamic_cast<Tca*>(p);
    return tca != nullptr && tca->is_event_clocked();
}

void Tcb::on_cascade_clock() noexcept {
    if (!is_enabled()) return;
    const bool is_ex = bus_ != nullptr && nvm_family_for_name(bus_->device().name) == NvmFamily::Ex;
    const bool is_dx = bus_ != nullptr && nvm_family_for_name(bus_->device().name) == NvmFamily::Dx;
    if (effective_clksel() == 3U && !is_dx) return;
    const char* name = effective_clksel() == 3U ? "TCA1" : (is_ex ? "TCE0" : "TCA0");
    if (!is_event_cascaded(name)) return;
    // The TCA's own prescaler is bypassed in event-clock mode, so one
    // event is one counter clock here as well.
    event_prescaler_ = 0U;
    perform_tick(true);
    update_interrupt_state();
    update_outputs();
}

Tcb::Tcb(std::string name, const TcbDescriptor& desc) 
    : name_(std::move(name)), desc_(desc) {
    if (name_.size() > 3 && std::isdigit(name_[3])) {
        index_ = static_cast<u8>(name_[3] - '0');
    }
    if (desc_.ctrla_address != 0U) {
        std::vector<u16> addrs = {
            desc_.ctrla_address, desc_.ctrlb_address, desc_.evctrl_address,
            desc_.intctrl_address, desc_.intflags_address, desc_.status_address,
            desc_.dbgctrl_address, desc_.temp_address,
            desc_.cnt_address, static_cast<u16>(desc_.cnt_address + 1),
            desc_.ccmp_address, static_cast<u16>(desc_.ccmp_address + 1)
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

void Tcb::reset() noexcept {
    ctrla_ = 0;
    ctrlb_ = 0;
    evctrl_ = 0;
    intctrl_ = 0;
    intflags_ = 0;
    status_ = 0;
    dbgctrl_ = 0;
    temp_ = 0;
    cnt_ = 0;
    ccmp_ = 0;
    prescaler_counter_ = 0;
    last_event_level_ = false;
    last_count_event_level_ = false;
    update_interrupt_state();
    update_active_state();
}

std::span<const AddressRange> Tcb::mapped_ranges() const noexcept {
    size_t count = 0;
    while (count < ranges_.size() && ranges_[count].begin != 0) count++;
    return {ranges_.data(), count};
}

u8 Tcb::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.ctrlb_address) return ctrlb_;
    if (address == desc_.evctrl_address) return evctrl_;
    if (address == desc_.intctrl_address) return intctrl_;
    if (address == desc_.intflags_address) return intflags_;
    if (address == desc_.status_address) return status_;
    if (address == desc_.dbgctrl_address) return dbgctrl_;
    if (address == desc_.temp_address) return temp_;

    // 16-bit registers: Low byte first latches High byte into TEMP
    if (address == desc_.cnt_address) {
        temp_ = static_cast<u8>((cnt_ >> 8U) & 0xFFU);
        return static_cast<u8>(cnt_ & 0xFFU);
    }
    if (address == desc_.cnt_address + 1) return temp_;
    
    if (address == desc_.ccmp_address) {
        temp_ = static_cast<u8>((ccmp_ >> 8U) & 0xFFU);
        const u8 mode = get_mode();
        if (mode >= 2U && mode <= 5U && (intflags_ & 0x01U) != 0U) {
            intflags_ &= static_cast<u8>(~0x01U);
            update_interrupt_state();
        }
        return static_cast<u8>(ccmp_ & 0xFFU);
    }
    if (address == desc_.ccmp_address + 1) return temp_;

    return 0x00;
}


void Tcb::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        const bool was_enabled = is_enabled();
        ctrla_ = value;
        if (!was_enabled && is_enabled() && get_mode() == 6U) {
            if ((evctrl_ & 0x01U) == 0U && cnt_ < ccmp_) {
                status_ |= 0x01U;
            } else {
                status_ &= ~0x01U;
            }
        }
        update_interrupt_state();
        update_active_state();
    } else if (address == desc_.ctrlb_address) {
        ctrlb_ = value;
    } else if (address == desc_.evctrl_address) {
        evctrl_ = value;
    } else if (address == desc_.intctrl_address) {
        intctrl_ = value;
        update_interrupt_state();
    } else if (address == desc_.intflags_address) {
        intflags_ &= ~value;
        update_interrupt_state();
    } else if (desc_.dbgctrl_address != 0U && address == desc_.dbgctrl_address) {
        dbgctrl_ = value;
    } else if (address == desc_.temp_address) {
        temp_ = value;
    } else if (address == desc_.cnt_address) {
        temp_ = value;
    } else if (address == desc_.cnt_address + 1) {
        cnt_ = (static_cast<u16>(value) << 8U) | temp_;
        if (is_enabled() && get_mode() == 6U && cnt_ < ccmp_) {
            status_ |= 0x01U;
        }
    } else if (address == desc_.ccmp_address) {
        if (get_mode() == 7U) {
            ccmp_ = (ccmp_ & 0xFF00U) | value; // PWM8: independent 8-bit CCMPL
        } else {
            temp_ = value;
        }
    } else if (address == desc_.ccmp_address + 1) {
        if (get_mode() == 7U) {
            ccmp_ = (ccmp_ & 0x00FFU) | (static_cast<u16>(value) << 8U); // PWM8: independent 8-bit CCMPH
        } else {
            ccmp_ = (static_cast<u16>(value) << 8U) | temp_;
        }
    }
    update_outputs();
}


void Tcb::tick(u64 elapsed_cycles) noexcept {
    if (!is_enabled()) return;

    // NOTE: the ASYNC bit (CTRLB bit 6) only selects asynchronous output
    // updates in Single-Shot mode; it is NOT a clock source, so it plays no
    // role here. All counting derives from CLKSEL below.
    const u8 width = clksel_width();
    const u8 clksel = effective_clksel();
    bool ticked = false;

    // Resolve the CLK_PER-derived divisor. Zero means "no clock here":
    // EVENT (handled in on_event), reserved selections, or a stopped or
    // missing sibling TCA/TCE all freeze the counter.
    u32 divisor = 0U;
    if (clksel == 0) {
        divisor = 1U; // CLK_PER
    } else if (clksel == 1) {
        divisor = 2U; // CLK_PER / 2
    } else if (clksel == 2) {
        // CLKTCA from TCA0 (TCE0 on AVR-Ex).
        const bool is_ex = bus_ != nullptr
            && nvm_family_for_name(bus_->device().name) == NvmFamily::Ex;
        divisor = sibling_tca_divisor(is_ex ? "TCE0" : "TCA0");
    } else if (clksel == 3 && width == 3U && bus_ != nullptr
               && nvm_family_for_name(bus_->device().name) == NvmFamily::Dx) {
        // AVR-Dx only: CLKTCA from TCA1.
        divisor = sibling_tca_divisor("TCA1");
    }

    if (divisor != 0U) {
        for (u64 i = 0; i < elapsed_cycles; ++i) {
            bool fire = false;
            if (++prescaler_counter_ >= divisor) {
                prescaler_counter_ = 0;
                fire = true;
            }
            perform_tick(fire);
            if (fire) ticked = true;
        }
    }

    if (ticked) {
        update_interrupt_state();
    }
    update_outputs();
}

void Tcb::handle_matches() {
    u8 mode = get_mode();
    if (mode == 0 || mode == 1) { // Periodic or 8-bit PWM
        // Handled in perform_tick for precise reset
    }
}

void Tcb::perform_tick(bool clock_event) {
    if (!clock_event) return;

    // CNTMODE encoding (megaAVR-0 and AVR-Dx/Ex agree): 0=INT periodic,
    // 1=TIMEOUT check, 2=CAPT capture, 3=FRQ, 4=PW, 5=FRQPW, 6=SINGLE
    // single-shot, 7=PWM8 8-bit PWM.
    u8 mode = get_mode();

    // Periodic Interrupt / PWM
    auto raise_capt = [&]() {
        intflags_ |= 0x01U;
        if (evsys_ && desc_.capt_generator_id != 0U) {
            evsys_->trigger_event(desc_.capt_generator_id);
        }
    };

    if (mode == 0) { // Periodic Interrupt
        if (cnt_ >= ccmp_) {
            cnt_ = 0;
            raise_capt();
        } else {
            cnt_++;
        }
    } else if (mode == 1) { // Time-Out Check: counts only between edges
        if (status_ & 0x01) { // RUN: started by a start edge in on_event
            cnt_++;
            if (cnt_ >= ccmp_) {
                raise_capt(); // CAPT: TOP reached before the stop edge
                status_ &= ~0x01U; // stop; CNT holds TOP until restarted
            }
        }
    } else if (mode == 7) { // 8-bit PWM
        // TOP = CCMPL (period CCMPL+1); output clears at CCMPH (duty).
        u8 per = static_cast<u8>(ccmp_ & 0xFFU);
        u8 cnt_l = static_cast<u8>(cnt_ & 0xFFU);
        if (cnt_l >= per) {
            cnt_l = 0;
            raise_capt();
        } else {
            cnt_l++;
        }
        cnt_ = (cnt_ & 0xFF00U) | cnt_l;
    } else if (mode == 6) { // Single-shot: runs only while STATUS.RUN is set
        if (status_ & 0x01U) {
            if (cnt_ >= ccmp_) {
                cnt_ = 0;
                status_ &= ~0x01U; // Clear RUN in STATUS
                raise_capt();
            } else {
                cnt_++;
            }
        }
    } else {
        // Measurement Modes (2-5): counter free-runs; overflow sets OVF (bit 1) on AVR-Dx/Ex
        cnt_++;
        if (cnt_ == 0U && clksel_width() == 3U) {
            intflags_ |= 0x02U; // OVF
        }
    }
}

void Tcb::set_event_system(EventSystem* evsys) noexcept {
    evsys_ = evsys;
    if (evsys_) {
        const u16 base = evsys_->users_base();
        if (desc_.user_event_address != 0U && desc_.user_event_address >= base) {
            u8 user_index = static_cast<u8>(desc_.user_event_address - base);
            evsys_->register_user_callback(user_index, [this](bool level) { on_event(level); });
        }
        if (desc_.count_user_event_address != 0U && desc_.count_user_event_address >= base) {
            u8 count_index = static_cast<u8>(desc_.count_user_event_address - base);
            evsys_->register_user_callback(count_index, [this](bool level) { on_count_event(level); });
        }
    }
}

void Tcb::on_count_event(bool level) noexcept {
    const bool rising = level;
    last_count_event_level_ = level;
    if (!is_enabled()) return;
    if (clksel_width() == 3U && effective_clksel() == 7U && rising) {
        perform_tick(true);
        update_interrupt_state();
        update_outputs();
    }
}

void Tcb::on_event(bool level) noexcept {
    const bool rising = level;
    const bool falling = !level && last_event_level_;
    last_event_level_ = level;

    if (!is_enabled()) return;

    const u8 mode = get_mode();
    const bool edge_select = (evctrl_ & 0x10U) != 0U; // bit 4: 0=Rising, 1=Falling
    const bool match_edge = edge_select ? falling : rising;
    const bool opposite_edge = edge_select ? rising : falling;

    // Fallback EVENT clock on CAPT user channel when no separate COUNT user channel exists
    if (desc_.count_user_event_address == 0U &&
        clksel_width() == 3U && effective_clksel() == 7U && match_edge) {
        perform_tick(true);
        update_interrupt_state();
    }

    if (!(evctrl_ & 0x01U)) return; // CAPTEI

    auto raise_capt = [&]() {
        intflags_ |= 0x01U;
        if (evsys_ && desc_.capt_generator_id != 0U) {
            evsys_->trigger_event(desc_.capt_generator_id);
        }
    };

    bool updated = false;

    if (mode == 1) { // Time-Out Check: matching edges alternate start/stop
        if (match_edge) {
            if (status_ & 0x01U) {
                status_ &= ~0x01U; // stop edge: freeze, CNT holds elapsed
            } else {
                cnt_ = 0U; // start edge: restart from BOTTOM
                status_ |= 0x01U;
            }
        }
        return;
    }

    if (mode == 6) { // Single-Shot: trigger pulse on matching edge
        if (match_edge) {
            cnt_ = 0U;
            status_ |= 0x01U;
            update_outputs();
        }
        return;
    }

    if (mode == 2) { // Input Capture
        if (match_edge) {
            ccmp_ = cnt_;
            raise_capt();
            updated = true;
        }
    } else if (mode == 3) { // Frequency Measurement
        if (match_edge) {
            ccmp_ = cnt_;
            cnt_ = 0;
            raise_capt();
            updated = true;
        }
    } else if (mode == 4) { // Pulse Width Measurement
        if (match_edge) {
            cnt_ = 0;
            status_ |= 0x01U;
        } else if (opposite_edge && (status_ & 0x01U)) {
            ccmp_ = cnt_;
            status_ &= ~0x01U;
            raise_capt();
            updated = true;
        }
    } else if (mode == 5) { // Frequency and Pulse-Width Measurement (FRQPW)
        if (match_edge) {
            if (status_ & 0x01U) {
                ccmp_ = cnt_;
                raise_capt();
                updated = true;
            }
            cnt_ = 0;
            status_ |= 0x01U;
        } else if (opposite_edge && (status_ & 0x01U)) {
            // Capture pulse width into CCMP and keep counting for full period
            ccmp_ = cnt_;
            raise_capt();
            updated = true;
        }
    }
    if (updated) {
        update_interrupt_state();
    }
}

bool Tcb::pending_interrupt_request(InterruptRequest& request) const noexcept {
    const u8 mask = (clksel_width() == 3U) ? 0x03U : 0x01U;
    if ((intflags_ & intctrl_ & mask) != 0U) {
        request.vector_index = desc_.vector_index;
        return true;
    }
    return false;
}

bool Tcb::consume_interrupt_request(InterruptRequest& request) noexcept {
    // AVR8X INTFLAGS are W1C (or cleared on CCMP read in capture modes), never auto-cleared on vectoring.
    return pending_interrupt_request(request);
}

bool Tcb::get_wo_level() const noexcept {
    const bool init_high = (ctrlb_ & 0x20U) != 0U; // CCMPINIT
    if (!is_enabled()) return init_high;
    const u8 mode = get_mode();
    if (mode == 0) return cnt_ < ccmp_;
    if (mode == 6) return (status_ & 0x01U) ? true : init_high;
    if (mode == 7) return (cnt_ & 0xFFU) < (ccmp_ >> 8U); // CCMPH is duty
    return false; // Capture modes (2-5) and timeout check (1) do not drive WO
}

void Tcb::on_routing_changed() noexcept {
    update_outputs();
}

void Tcb::update_outputs() noexcept {
    if (!port_mux_) return;
    bool en = ctrlb_ & 0x10; // CCEN
    port_mux_->drive_tcb_wo(index_, get_wo_level(), en);
}

void Tcb::update_interrupt_state() noexcept {
    const u8 mask = (clksel_width() == 3U) ? 0x03U : 0x01U;
    bool pending = (intflags_ & intctrl_ & mask) != 0U;
    set_interrupt_pending(pending);
}

void Tcb::update_active_state() noexcept
{
    if (bus_) {
        bool active = is_enabled();
        bus_->set_peripheral_active(this, active);
    }
}

void Tcb::on_power_state_change() noexcept
{
    update_active_state();
}

} // namespace vioavr::core
