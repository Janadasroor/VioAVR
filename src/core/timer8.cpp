#include "vioavr/core/timer8.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/logger.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/adc.hpp"
#include "vioavr/core/dac.hpp"
#include "vioavr/core/usi.hpp"
#include <algorithm>
#include <vector>

namespace vioavr::core {

namespace {
constexpr u8 kWgm00 = 0x01U;
constexpr u8 kWgm01 = 0x02U;
constexpr u8 kWgm02 = 0x08U;
constexpr u8 kCsMask = 0x07U;
constexpr u8 kAssrTcr2bub = 0x01U;
constexpr u8 kAssrTcr2aub = 0x02U;
constexpr u8 kAssrOcr2bub = 0x04U;
constexpr u8 kAssrOcr2aub = 0x08U;
constexpr u8 kAssrTcn2ub = 0x10U;
constexpr u8 kAssrAs2 = 0x20U;
constexpr u8 kAssrExclk = 0x40U;
}

Timer8::Timer8(std::string_view name, const Timer8Descriptor& desc, PinMux* pin_mux) noexcept
    : pin_mux_(pin_mux), name_(name), desc_(desc)
{
    std::vector<u16> addrs = {
        desc_.tcnt_address, desc_.ocra_address, desc_.ocrb_address,
        desc_.tifr_address, desc_.timsk_address, desc_.tccra_address, desc_.tccrb_address,
        desc_.assr_address
    };
    std::sort(addrs.begin(), addrs.end());
    size_t ri = 0;
    ranges_.fill({0, 0});
    for (size_t i = 0; i < addrs.size(); ++i) {
        if (addrs[i] == 0) continue;
        if (ri > 0 && addrs[i] == ranges_[ri-1].end + 1) {
             ranges_[ri-1].end = addrs[i];
        } else {
             ranges_[ri++] = {addrs[i], addrs[i]};
        }
    }
}

std::string_view Timer8::name() const noexcept
{
    return name_;
}

std::span<const AddressRange> Timer8::mapped_ranges() const noexcept
{
    size_t count = 0;
    while (count < ranges_.size() && ranges_[count].begin != 0) count++;
    return {ranges_.data(), count};
}

ClockDomain Timer8::clock_domain() const noexcept
{
    return async_mode_enabled() ? ClockDomain::async_timer : ClockDomain::io;
}

void Timer8::reset() noexcept
{
    tcnt_ = 0U;
    ocra_ = 0U;
    ocrb_ = 0U;
    ocra_buffer_ = 0U;
    ocrb_buffer_ = 0U;
    tccra_ = desc_.tccra_reset;
    tccrb_ = desc_.tccrb_reset;
    assr_ = desc_.assr_reset;
    timsk_ = 0U;
    tifr_ = 0U;
    mode_ = Mode::normal;
    counting_up_ = true;
    cycle_accumulator_ = 0U;
    tosc_accumulator_ = 0U;
    async_busy_countdown_ = 0U;
    last_clk_pin_state_ = 0U;
    last_tosc1_state_ = 0U;
    update_mode();
    update_pin_ownership();
    update_interrupt_state();
    update_active_state();
}

void Timer8::tick(const u64 elapsed_cycles) noexcept
{
    const u8 cs = tccrb_ & desc_.cs_mask;
    const bool is_async = async_mode_enabled();
    const bool has_assr = has_async_status_register();
    const u8 busy_mask = has_assr
        ? static_cast<u8>(desc_.tcn2ub_mask | desc_.ocr2aub_mask | desc_.ocr2bub_mask | desc_.tcr2aub_mask | desc_.tcr2bub_mask)
        : 0U;

    if (cs == 0U && !is_async && (assr_ & busy_mask) == 0U) {
        return;
    }

    if (power_reduction_enabled()) {
        return;
    }

    if (elapsed_cycles > 0U && (assr_ & busy_mask) != 0U) {
        retire_async_busy(elapsed_cycles);
    }

    if (is_async) {
        if (!(assr_ & desc_.exclk_mask)) {
            tosc_accumulator_ += elapsed_cycles;
            const u64 tosc_div = (bus_ && bus_->device().cpu_frequency_hz >= 32768U)
                ? (bus_->device().cpu_frequency_hz / 32768U)
                : 488ULL;
            const u64 tosc_ticks = tosc_accumulator_ / tosc_div;
            tosc_accumulator_ %= tosc_div;
            if (tosc_ticks > 0) {
                tick_async(tosc_ticks, false);
            }
        }
        return;
    }

    if (cs == 0U) return;

    if ((!has_assr && cs <= 5) || (has_assr && cs <= 7)) {
        static constexpr u8 sync_shifts[]  = {0, 0, 3, 6, 8, 10};
        static constexpr u8 async_shifts[] = {0, 0, 3, 5, 6, 7, 8, 10};
        const u8 shift = has_assr ? async_shifts[cs] : sync_shifts[cs];
        cycle_accumulator_ += elapsed_cycles;
        const u64 ticks = cycle_accumulator_ >> shift;
        cycle_accumulator_ &= (1ULL << shift) - 1ULL;
        if (ticks > 0) perform_ticks(ticks);
    } else {
        // External clock via T pin
        for (u64 cycle = 0; cycle < elapsed_cycles; ++cycle) {
            if (bus_ && desc_.t_pin_address != 0U) {
                // Pin sampling happens on every cycle
                const u8 current_state = (bus_->read_data(desc_.t_pin_address) >> desc_.t_pin_bit) & 0x01U;
                const bool edge = (cs == 6) ? (last_clk_pin_state_ == 1 && current_state == 0) : (last_clk_pin_state_ == 0 && current_state == 1);
                if (edge) {
                    perform_tick();
                }
                last_clk_pin_state_ = current_state;
            }
        }
    }
}

void Timer8::tick_async(const u64 elapsed_ticks, const bool retire_busy) noexcept
{
    if (power_reduction_enabled()) {
        return;
    }
    if (retire_busy && elapsed_ticks > 0U) {
        retire_async_busy(elapsed_ticks * 512U);
    }
    if (!async_mode_enabled()) {
        return;
    }

    const u8 cs = tccrb_ & desc_.cs_mask;
    if (cs == 0) {
        return;
    }

    const bool is_async_timer = has_async_status_register();
    if ((!is_async_timer && cs <= 5) || (is_async_timer && cs <= 7)) {
        static const u16 sync_prescalers[] = {0, 1, 8, 64, 256, 1024};
        static const u16 async_prescalers[] = {0, 1, 8, 32, 64, 128, 256, 1024};
        const u16 divisor = is_async_timer ? async_prescalers[cs] : sync_prescalers[cs];
        cycle_accumulator_ += elapsed_ticks;
        const u64 ticks = cycle_accumulator_ / divisor;
        cycle_accumulator_ %= divisor;
        perform_ticks(ticks);
    }
}

bool Timer8::on_external_pin_change(u16 address, u8 bit, PinLevel level) noexcept
{
    if (desc_.tosc1_pin_address != 0U && address == desc_.tosc1_pin_address && bit == desc_.tosc1_pin_bit) {
        if (async_mode_enabled()) {
            bool high = (level == PinLevel::high);
            if (last_tosc1_state_ == 0U && high) { // Rising edge
                tick_async(1U, true);
            }
            last_tosc1_state_ = high ? 1U : 0U;
            return true;
        }
    }
    return false;
}

u8 Timer8::read(const u16 address) noexcept
{
    if (address == desc_.tcnt_address) return tcnt_;
    if (address == desc_.ocra_address) return ocra_buffer_;
    if (address == desc_.ocrb_address) return ocrb_buffer_;
    if (address == desc_.tccra_address) return tccra_;
    if (address == desc_.tccrb_address) return tccrb_;
    if (address == desc_.assr_address) return assr_;
    if (address == desc_.timsk_address) return timsk_;
    if (address == desc_.tifr_address) return tifr_;
    return 0U;
}

void Timer8::write(const u16 address, const u8 value) noexcept
{
    if (address == desc_.tcnt_address) {
        tcnt_ = value;
        mark_async_busy(address);
    }
    else if (desc_.ocra_address != 0U && address == desc_.ocra_address) {
        ocra_buffer_ = value;
        bool is_pwm = (mode_ != Mode::normal && mode_ != Mode::ctc_ocra);
        const u8 cs_mask = desc_.cs_mask ? desc_.cs_mask : 0x07U;
        const bool is_stopped = (tccrb_ & cs_mask) == 0U;
        if (!is_pwm || is_stopped) {
            ocra_ = value;
        }
        mark_async_busy(address);
    }
    else if (desc_.ocrb_address != 0U && address == desc_.ocrb_address) {
        ocrb_buffer_ = value;
        bool is_pwm = (mode_ != Mode::normal && mode_ != Mode::ctc_ocra);
        const u8 cs_mask = desc_.cs_mask ? desc_.cs_mask : 0x07U;
        const bool is_stopped = (tccrb_ & cs_mask) == 0U;
        if (!is_pwm || is_stopped) {
            ocrb_ = value;
        }
        mark_async_busy(address);
    }
    else if (desc_.tccra_address != 0U && address == desc_.tccra_address) {
        tccra_ = value;
        update_mode();
        if (mode_ == Mode::normal || mode_ == Mode::ctc_ocra) {
            ocra_ = ocra_buffer_;
            ocrb_ = ocrb_buffer_;
        }
        update_pin_ownership();
        mark_async_busy(address);
    }
    else if (desc_.tccrb_address != 0U && address == desc_.tccrb_address) {
        const u8 foc_mask = static_cast<u8>(desc_.foca_mask | (desc_.tccra_address != 0U ? desc_.focb_mask : 0U));
        tccrb_ = static_cast<u8>(value & ~foc_mask);
        update_mode();
        if (mode_ == Mode::normal || mode_ == Mode::ctc_ocra) {
            ocra_ = ocra_buffer_;
            ocrb_ = ocrb_buffer_;
        }
        update_pin_ownership();
        // Force Output Compare: only in non-PWM modes; drives OCnx pin only (no OCFnx, no interrupt/triggers)
        if (mode_ == Mode::normal || mode_ == Mode::ctc_ocra) {
            if (value & desc_.foca_mask) {
                apply_pin_action(pin_a_, get_pin_action_a());
            }
            if (desc_.tccra_address != 0U && (value & desc_.focb_mask)) {
                apply_pin_action(pin_b_, get_pin_action_b());
            }
        }
        mark_async_busy(address);
        update_active_state();
    }
    else if (desc_.assr_address != 0U && address == desc_.assr_address) {
        const u8 old_as2 = assr_ & desc_.as2_mask;
        assr_ = static_cast<u8>((assr_ & (desc_.tcn2ub_mask | desc_.ocr2aub_mask | desc_.ocr2bub_mask | desc_.tcr2aub_mask | desc_.tcr2bub_mask)) | (value & (desc_.as2_mask | desc_.exclk_mask)));
        if ((assr_ & desc_.as2_mask) != old_as2) {
            cycle_accumulator_ = 0U;
            tosc_accumulator_ = 0U;
        }
    }
    else if (address == desc_.timsk_address) {
        timsk_ = value;
        update_interrupt_state();
    }
    else if (address == desc_.tifr_address) {
        tifr_ &= static_cast<u8>(~value);
        update_interrupt_state();
    }
}

bool Timer8::pending_interrupt_request(InterruptRequest& request) const noexcept
{
    if ((tifr_ & desc_.compare_a_enable_mask) && (timsk_ & desc_.compare_a_enable_mask)) {
        request = {desc_.compare_a_vector_index, 0U};
        return true;
    }
    if ((tifr_ & desc_.compare_b_enable_mask) && (timsk_ & desc_.compare_b_enable_mask)) {
        request = {desc_.compare_b_vector_index, 0U};
        return true;
    }
    if ((tifr_ & desc_.overflow_enable_mask) && (timsk_ & desc_.overflow_enable_mask)) {
        request = {desc_.overflow_vector_index, 0U};
        return true;
    }
    return false;
}

bool Timer8::consume_interrupt_request(InterruptRequest& request) noexcept
{
    if (pending_interrupt_request(request)) {
        if (request.vector_index == desc_.compare_a_vector_index) tifr_ &= ~desc_.compare_a_enable_mask;
        else if (request.vector_index == desc_.compare_b_vector_index) tifr_ &= ~desc_.compare_b_enable_mask;
        else tifr_ &= ~desc_.overflow_enable_mask;
        update_interrupt_state();
        return true;
    }
    return false;
}

void Timer8::connect_compare_output_a(GpioPort& port, const u8 bit) noexcept { pin_a_ = {&port, bit}; }
void Timer8::connect_compare_output_b(GpioPort& port, const u8 bit) noexcept { pin_b_ = {&port, bit}; }

void Timer8::connect_adc_auto_trigger(Adc& adc) noexcept
{
    adc_compare_trigger_ = &adc;
}

void Timer8::connect_adc_overflow_auto_trigger(Adc& adc) noexcept
{
    adc_overflow_trigger_ = &adc;
}

bool Timer8::power_reduction_enabled() const noexcept
{
    if (!bus_ || desc_.pr_address == 0U || desc_.pr_bit == 0xFFU) {
        return false;
    }

    // PRR bit 1 = Disabled/Powered Down
    return (bus_->read_data(desc_.pr_address) & (1U << desc_.pr_bit)) != 0;
}

void Timer8::update_mode() noexcept
{
    if (desc_.tccra_address == 0U && desc_.tccrb_address != 0U) {
        // Classic single-register TCCR0/TCCR2 (ATmega8/16/32/64/128/162/8515/8535):
        // bit 6 = WGM0, bit 3 = WGM1.
        const u8 wgm = static_cast<u8>(((tccrb_ & 0x08U) >> 2U) | ((tccrb_ & 0x40U) >> 6U));
        static const Mode single_modes[] = {
            Mode::normal, Mode::pc_pwm_ff, Mode::ctc_ocra, Mode::fast_pwm_ff
        };
        mode_ = single_modes[wgm & 0x03U];
        return;
    }

    // Extract WGM bits. wgm0_mask is usually in TCCRA, wgm2_mask in TCCRB bit 3.
    const u8 wgm01 = (tccra_ & desc_.wgm0_mask);
    const u8 wgm2 = (tccrb_ & desc_.wgm2_mask) ? 4U : 0U;
    const u8 wgm = wgm2 | wgm01;

    static const Mode modes[] = {
        Mode::normal, Mode::pc_pwm_ff, Mode::ctc_ocra, Mode::fast_pwm_ff,
        Mode::normal, Mode::pc_pwm_ocra, Mode::normal, Mode::fast_pwm_ocra
    };
    mode_ = modes[wgm & 0x07U];
}

void Timer8::perform_tick() noexcept
{
    const u8 top = get_top();
    const bool is_phase_correct = (mode_ == Mode::pc_pwm_ff || mode_ == Mode::pc_pwm_ocra);
    const bool is_fast_pwm = (mode_ == Mode::fast_pwm_ff || mode_ == Mode::fast_pwm_ocra);

    // 2. Perform the counter increment/wrap logic
    bool pc_match_up = counting_up_;
    bool pc_flip_after_match = false;
    if (is_phase_correct) {
        if (top == 0U) {
            tcnt_ = 0U;
            ocra_ = ocra_buffer_;
            ocrb_ = ocrb_buffer_;
            handle_overflow();
            pc_match_up = counting_up_;
            pc_flip_after_match = true;
        } else if (counting_up_) {
            if (tcnt_ == top) {
                counting_up_ = false;
                tcnt_--;
                pc_match_up = false;
            } else if (tcnt_ > top) {
                // Counter started above TOP: count up to MAX and wrap to 0
                if (tcnt_ == 0xFFU) {
                    tcnt_ = 0U;
                    handle_overflow();
                } else {
                    tcnt_++;
                }
                pc_match_up = true;
            } else {
                tcnt_++;
                pc_match_up = true;
                if (tcnt_ == top) {
                    ocra_ = ocra_buffer_;
                    ocrb_ = ocrb_buffer_;
                    pc_flip_after_match = true;
                }
            }
        } else {
            if (tcnt_ == 0U) {
                counting_up_ = true;
                tcnt_++;
                pc_match_up = true;
            } else {
                tcnt_--;
                pc_match_up = false;
                if (tcnt_ == 0U) {
                    handle_overflow();
                    pc_flip_after_match = true;
                }
            }
        }
    } else if (is_fast_pwm) {
        if (tcnt_ == top || tcnt_ == 0xFFU) {
            handle_overflow();
            ocra_ = ocra_buffer_;
            ocrb_ = ocrb_buffer_;
            tcnt_ = 0;
        } else {
            tcnt_++;
        }
    } else { // Normal or CTC
        if (tcnt_ == top) {
            // Datasheet: TOV set at MAX. In CTC with TOP<MAX the counter
            // clears before MAX so no overflow; with TOP==MAX both flags set.
            if (mode_ != Mode::ctc_ocra || top == 0xFFU) handle_overflow();
            tcnt_ = 0;
        } else if (tcnt_ == 0xFFU) {
            // CTC with TCNT > OCR0A wraps MAX -> 0 and sets TOV0
            handle_overflow();
            tcnt_ = 0;
        } else {
            tcnt_++;
        }
    }

    // 3. Sample matches (single match per ramp crossing to avoid PC-PWM double match)
    if (is_phase_correct) {
        if (desc_.ocra_address != 0U && tcnt_ == ocra_) handle_compare_match_a(pc_match_up);
        if (desc_.ocrb_address != 0U && tcnt_ == ocrb_) handle_compare_match_b(pc_match_up);
        if (pc_flip_after_match) {
            counting_up_ = !counting_up_;
        }
    } else {
        // Fast PWM: Update pins at BOTTOM first, then apply compare matches so
        // OCRnx == 0 clears (or sets) the pin instead of being overwritten to 100% DC.
        if (is_fast_pwm && (tcnt_ == 0 || top == 0)) {
            for (auto* p : {&pin_a_, &pin_b_}) {
                auto action = (p == &pin_a_) ? get_pin_action_a() : get_pin_action_b();
                if (action == PinAction::clear) apply_pin_action(*p, PinAction::set);
                else if (action == PinAction::set) apply_pin_action(*p, PinAction::clear);
            }
        }
        if (desc_.ocra_address != 0U && tcnt_ == ocra_) handle_compare_match_a();
        if (desc_.ocrb_address != 0U && tcnt_ == ocrb_) handle_compare_match_b();
    }
}

void Timer8::perform_ticks(const u64 ticks) noexcept
{
    for (u64 i = 0; i < ticks; ++i) {
        perform_tick();
    }
}

u8 Timer8::get_top() const noexcept
{
    switch (mode_) {
    case Mode::ctc_ocra:
    case Mode::pc_pwm_ocra:
    case Mode::fast_pwm_ocra: return ocra_;
    default: return 0xFFU;
    }
}

void Timer8::connect_dac_auto_trigger(Dac& dac) noexcept
{
    dac_trigger_ = &dac;
}

void Timer8::connect_usi_timer0_clock(Usi& usi) noexcept
{
    usi_timer0_trigger_ = &usi;
}

void Timer8::handle_compare_match_a(const bool counting_up_override) noexcept
{
    tifr_ |= desc_.compare_a_enable_mask;
    update_interrupt_state();
    
    PinAction action = get_pin_action_a();
    if (mode_ == Mode::pc_pwm_ff || mode_ == Mode::pc_pwm_ocra) {
        const u8 top = get_top();
        if (ocra_ == 0U) {
            if (action == PinAction::clear) action = PinAction::clear;
            else if (action == PinAction::set) action = PinAction::set;
        } else if (ocra_ >= top) {
            if (action == PinAction::clear) action = PinAction::set;
            else if (action == PinAction::set) action = PinAction::clear;
        } else if (action == PinAction::clear) { // Non-inverting
            action = counting_up_override ? PinAction::clear : PinAction::set;
        } else if (action == PinAction::set) { // Inverting
            action = counting_up_override ? PinAction::set : PinAction::clear;
        }
    }
    
    apply_pin_action(pin_a_, action);

    if (adc_compare_trigger_) {
        adc_compare_trigger_->notify_auto_trigger(desc_.compare_a_trigger_source);
    }
    if (dac_trigger_) {
        dac_trigger_->notify_auto_trigger(desc_.compare_a_trigger_source);
    }
    if (usi_timer0_trigger_) {
        usi_timer0_trigger_->on_timer0_clock();
    }
}

void Timer8::handle_compare_match_b(const bool counting_up_override) noexcept
{
    tifr_ |= desc_.compare_b_enable_mask;
    update_interrupt_state();
    PinAction action = get_pin_action_b();
    if (mode_ == Mode::pc_pwm_ff || mode_ == Mode::pc_pwm_ocra) {
        const u8 top = get_top();
        if (ocrb_ == 0U) {
            if (action == PinAction::clear) action = PinAction::clear;
            else if (action == PinAction::set) action = PinAction::set;
        } else if (ocrb_ >= top) {
            if (action == PinAction::clear) action = PinAction::set;
            else if (action == PinAction::set) action = PinAction::clear;
        } else if (action == PinAction::clear) { // Non-inverting
            action = counting_up_override ? PinAction::clear : PinAction::set;
        } else if (action == PinAction::set) { // Inverting
            action = counting_up_override ? PinAction::set : PinAction::clear;
        }
    }
    apply_pin_action(pin_b_, action);
}

void Timer8::handle_overflow() noexcept
{
    tifr_ |= desc_.overflow_enable_mask;
    update_interrupt_state();
    if (adc_overflow_trigger_) {
        adc_overflow_trigger_->notify_auto_trigger(desc_.overflow_trigger_source);
    }
    if (dac_trigger_) {
        dac_trigger_->notify_auto_trigger(desc_.overflow_trigger_source);
    }
}

void Timer8::apply_pin_action(std::optional<BoundPin> pin, PinAction action) noexcept
{
    if (!pin || !pin_mux_) return;
    
    bool level = false;
    bool is_output = true;

    if (action == PinAction::disconnected) return;

    auto current_state = pin_mux_->get_state_by_address(pin->port->port_address(), pin->bit);
    
    switch (action) {
    case PinAction::toggle: level = !current_state.drive_level; break;
    case PinAction::clear:  level = false; break;
    case PinAction::set:    level = true; break;
    default: return;
    }

    pin_mux_->update_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer, is_output, level);
}

void Timer8::update_pin_ownership() noexcept
{
    if (!pin_mux_) return;

    auto update_ownership = [&](std::optional<BoundPin>& pin, PinAction action) {
        if (!pin) return;
        if (action != PinAction::disconnected) {
            pin_mux_->claim_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer);
        } else {
            pin_mux_->release_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer);
        }
    };

    update_ownership(pin_a_, get_pin_action_a());
    update_ownership(pin_b_, get_pin_action_b());
}

Timer8::PinAction Timer8::get_pin_action_a() const noexcept
{
    if (desc_.tccra_address == 0U && desc_.tccrb_address != 0U) {
        return static_cast<PinAction>((tccrb_ >> 4U) & 0x03U);
    }
    return static_cast<PinAction>((tccra_ >> 6U) & 0x03U);
}

Timer8::PinAction Timer8::get_pin_action_b() const noexcept
{
    if (desc_.tccra_address == 0U && desc_.tccrb_address != 0U) {
        return PinAction::disconnected;
    }
    return static_cast<PinAction>((tccra_ >> 4U) & 0x03U);
}

bool Timer8::has_async_status_register() const noexcept
{
    return desc_.assr_address != 0U;
}

bool Timer8::async_mode_enabled() const noexcept
{
    return has_async_status_register() && (assr_ & desc_.as2_mask) != 0U;
}

void Timer8::mark_async_busy(const u16 address) noexcept
{
    if (!async_mode_enabled()) {
        return;
    }

    if (address == desc_.tcnt_address) assr_ |= desc_.tcn2ub_mask;
    else if (address == desc_.ocra_address) assr_ |= desc_.ocr2aub_mask;
    else if (address == desc_.ocrb_address) assr_ |= desc_.ocr2bub_mask;
    else if (address == desc_.tccra_address) assr_ |= desc_.tcr2aub_mask;
    else if (address == desc_.tccrb_address) assr_ |= desc_.tcr2bub_mask;
    
    // Roughly 1 TOSC cycle @ 32kHz is ~488 cycles @ 16MHz.
    async_busy_countdown_ = 512;
}

void Timer8::retire_async_busy(const u64 cycles) noexcept
{
    if (!has_async_status_register()) {
        return;
    }
    
    const u8 busy_mask = static_cast<u8>(desc_.tcn2ub_mask | desc_.ocr2aub_mask | desc_.ocr2bub_mask | desc_.tcr2aub_mask | desc_.tcr2bub_mask);
    if ((assr_ & busy_mask) == 0) {
        return;
    }

    // A busy bit should last at least 1 TOSC cycle.
    // At 16MHz CPU and 32.768kHz TOSC, that's ~488 cycles.
    if (async_busy_countdown_ > cycles) {
        async_busy_countdown_ -= static_cast<u16>(cycles);
    } else {
        async_busy_countdown_ = 0;
        assr_ &= static_cast<u8>(desc_.as2_mask | desc_.exclk_mask);
    }
}

void Timer8::update_interrupt_state() noexcept
{
    bool pending = false;
    if ((tifr_ & desc_.compare_a_enable_mask) && (timsk_ & desc_.compare_a_enable_mask)) {
        pending = true;
    }
    else if ((tifr_ & desc_.compare_b_enable_mask) && (timsk_ & desc_.compare_b_enable_mask)) {
        pending = true;
    }
    else if ((tifr_ & desc_.overflow_enable_mask) && (timsk_ & desc_.overflow_enable_mask)) {
        pending = true;
    }
    set_interrupt_pending(pending);
}

void Timer8::update_active_state() noexcept
{
    if (bus_) {
        bool active = running() && !power_reduction_enabled();
        bus_->set_peripheral_active(this, active);
    }
}

void Timer8::on_power_state_change() noexcept
{
    update_active_state();
}

}  // namespace vioavr::core
