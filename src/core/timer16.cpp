#include "vioavr/core/timer16.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/adc.hpp"
#include "vioavr/core/dac.hpp"
#include "vioavr/core/analog_comparator.hpp"
#include "vioavr/core/logger.hpp"
#include <algorithm>
#include <vector>

namespace vioavr::core {

static constexpr u8 CH_A = 0x01;
static constexpr u8 CH_B = 0x02;
static constexpr u8 CH_C = 0x04;
static constexpr u8 CH_D = 0x08;

namespace {
static void timer16_callback(u64 cycle, void* param) {
    static_cast<Timer16*>(param)->on_event(cycle);
}

constexpr u8 kIcf1  = 0x20U;
constexpr u8 kOcf1c = 0x08U;
constexpr u8 kOcf1b = 0x04U;
constexpr u8 kOcf1a = 0x02U;
constexpr u8 kOcf1d = 0x10U;
constexpr u8 kTov1  = 0x01U;

constexpr u8 kIcie1  = 0x20U;
constexpr u8 kOcie1c = 0x08U;
constexpr u8 kOcie1b = 0x04U;
constexpr u8 kOcie1a = 0x02U;
constexpr u8 kOcie1d = 0x10U;
constexpr u8 kToie1  = 0x01U;

constexpr u8 kIcnc1 = 0x80U;
constexpr u8 kIces1 = 0x40U;
}

Timer16::Timer16(std::string_view name, const Timer16Descriptor& desc, PinMux* pin_mux) noexcept
    : pin_mux_(pin_mux), name_(name), desc_(desc)
{
    std::vector<u16> addrs;
    auto add_16bit = [&](u16 addr) {
        if (addr == 0) return;
        if (desc_.tc1h_address != 0 || desc_.is_8bit_timer1) {
            addrs.push_back(addr); // single byte — high byte via TC1H register
        } else {
            addrs.push_back(addr);
            addrs.push_back(addr + 1);
        }
    };
    auto add_8bit = [&](u16 addr) { if (addr != 0) addrs.push_back(addr); };
    add_16bit(desc_.tcnt_address);
    add_16bit(desc_.ocra_address);
    add_16bit(desc_.ocrb_address);
    add_16bit(desc_.ocrc_address);
    add_16bit(desc_.ocrd_address);
    add_16bit(desc_.icr_address);
    add_8bit(desc_.tccra_address);
    add_8bit(desc_.tccrb_address);
    add_8bit(desc_.tccrc_address);
    add_8bit(desc_.tccrd_address);
    add_8bit(desc_.tccre_address);
    add_8bit(desc_.tc1h_address);
    add_8bit(desc_.dt1_address);
    add_8bit(desc_.timsk_address);
    add_8bit(desc_.tifr_address);
    add_8bit(desc_.etifr_address);
    add_8bit(desc_.etimsk_address);
    
    std::sort(addrs.begin(), addrs.end());
    addrs.erase(std::unique(addrs.begin(), addrs.end()), addrs.end());
    
    size_t ri = 0;
    ranges_.fill({0, 0});
    for (auto addr : addrs) {
        if (ri > 0 && addr == ranges_[ri-1].end + 1) {
            ranges_[ri-1].end = addr;
        } else if (ri < ranges_.size()) {
            ranges_[ri++] = {addr, addr};
        }
    }
}

std::string_view Timer16::name() const noexcept { return name_; }

std::span<const AddressRange> Timer16::mapped_ranges() const noexcept {
    size_t count = 0;
    while (count < ranges_.size() && ranges_[count].begin != 0) count++;
    return {ranges_.data(), count};
}

void Timer16::reset() noexcept {
    if (bus_) {
        bus_->scheduler().cancel(timer16_callback, this);
    }
    tcnt_ = 0U;
    ocra_ = 0U; ocrb_ = 0U; ocrc_ = 0U; ocrd_ = 0U;
    ocra_buffer_ = 0U; ocrb_buffer_ = 0U; ocrc_buffer_ = 0U; ocrd_buffer_ = 0U;
    icr_ = 0U;
    tccra_ = desc_.tccra_reset;
    tccrb_ = desc_.tccrb_reset;
    tccrc_ = desc_.tccrc_reset;
    tccrd_ = desc_.tccrd_reset;
    tccre_ = desc_.tccre_reset;
    dt1_ = 0U; dt_a_ = 0U; dt_b_ = 0U; dt_c_ = 0U; dt_d_ = 0U; tc1h_ = 0U;
    timsk_ = 0U; tifr_ = 0U;
    etimsk_ = 0U; etifr_ = 0U;
    temp_ = 0U;
    counting_up_ = true;
    icp_initialized_ = false;
    last_icp_state_ = 0U;
    last_t1_state_ = 0U;
    noise_canceler_register_ = 0U;
    noise_canceler_counter_ = 0U;
    icp_override_active_ = false;
    icp_override_level_ = false;
    cycle_accumulator_ = 0U;
    last_sync_cycle_ = bus_ ? bus_->domain_cycles(clock_domain()) : 0U;
    update_pin_ownership();
    update_interrupt_state();
}

void Timer16::tick(u64 elapsed_cycles) noexcept {
    if (bus_) {
        last_sync_cycle_ = bus_->domain_cycles(clock_domain());
    }
    if (power_reduction_enabled()) return;

    const u8 cs = desc_.is_8bit_timer1 ? (tccra_ & 0x0FU) : (tccrb_ & desc_.cs_mask);
    if (cs == 0) return; // Stopped

    u16 divisor = 0;
    if (desc_.is_8bit_timer1) {
        static constexpr u16 prescalers8[] = {
            0, 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384
        };
        divisor = prescalers8[cs];
    } else if (cs <= 5) {
        static constexpr u16 prescalers16[] = {0, 1, 8, 64, 256, 1024};
        divisor = prescalers16[cs];
    }
    if (divisor != 0) {
        
        cycle_accumulator_ += elapsed_cycles;
        const u64 ticks = cycle_accumulator_ / divisor;
        cycle_accumulator_ %= divisor;

        if (ticks > 0) {
            for (u64 i = 0; i < ticks; ++i) {
                perform_tick();
            }
            update_interrupt_state();
        }
    }
    if ((tccrb_ & desc_.icnc_mask) != 0U && elapsed_cycles > 0U) {
        advance_icp_noise_canceler(elapsed_cycles);
    }
    // CS=6,7: external clock on T1 pin — ticking handled in on_external_pin_change
}

void Timer16::sync() noexcept {
    if (!bus_) return;
    const u64 current = bus_->domain_cycles(clock_domain());
    if (current <= last_sync_cycle_) return;
    
    const u64 elapsed = current - last_sync_cycle_;
    last_sync_cycle_ = current;

    if (power_reduction_enabled()) return;

    const u8 cs = desc_.is_8bit_timer1 ? (tccra_ & 0x0FU) : (tccrb_ & desc_.cs_mask);
    if (cs == 0) return; // Stopped

    u16 divisor = 0;
    if (desc_.is_8bit_timer1) {
        static constexpr u16 prescalers8[] = {
            0, 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384
        };
        divisor = prescalers8[cs];
    } else if (cs <= 5) {
        static constexpr u16 prescalers16[] = {0, 1, 8, 64, 256, 1024};
        divisor = prescalers16[cs];
    }
    if (divisor != 0) {
        
        cycle_accumulator_ += elapsed;
        const u64 ticks = cycle_accumulator_ / divisor;
        cycle_accumulator_ %= divisor;

        if (ticks > 0) {
            for (u64 i = 0; i < ticks; ++i) {
                perform_tick();
            }
            update_interrupt_state();
        }
    }
    if ((tccrb_ & desc_.icnc_mask) != 0U && elapsed > 0U) {
        advance_icp_noise_canceler(elapsed);
    }
    // CS=6,7: external clock on T1 pin — ticking handled in on_external_pin_change
}

void Timer16::perform_tick() noexcept {
    // 1. Timer Counter Update
    u16 top = 0xFFFFU;
    bool update_ocr_at_top = false;
    bool update_ocr_at_bottom = false;
    bool is_phase_correct = false;

    u8 wgm = desc_.is_8bit_timer1 ? 0U : static_cast<u8>((tccra_ & 0x03U) | ((tccrb_ & desc_.wgm12_mask) >> 1));
    if (desc_.dt1_address != 0U && pin_mux_) {
        auto step_dt = [&](const std::optional<BoundPin>& pin, u8& cnt) {
            if (cnt > 0U && --cnt == 0U && pin) {
                pin_mux_->update_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer, true, true);
            }
        };
        step_dt(pin_a_, dt_a_);
        step_dt(pin_b_, dt_b_);
        step_dt(pin_c_, dt_c_);
        step_dt(pin_d_, dt_d_);
    }

    if (desc_.is_8bit_timer1) {
        top = (ocrc_ != 0U) ? ocrc_ : 0xFFU;
    } else switch (wgm) {
        case 0:  top = 0xFFFFU; break;
        case 1:  top = 0x00FFU; is_phase_correct = true; update_ocr_at_top = true; break;
        case 2:  top = 0x01FFU; is_phase_correct = true; update_ocr_at_top = true; break;
        case 3:  top = 0x03FFU; is_phase_correct = true; update_ocr_at_top = true; break;
        case 4:  top = ocra_; break;
        case 5:  top = 0x00FFU; update_ocr_at_top = true; break;
        case 6:  top = 0x01FFU; update_ocr_at_top = true; break;
        case 7:  top = 0x03FFU; update_ocr_at_top = true; break;
        case 8:  top = icr_; is_phase_correct = true; update_ocr_at_bottom = true; break;
        case 9:  top = ocra_; is_phase_correct = true; update_ocr_at_bottom = true; break;
        case 10: top = icr_; is_phase_correct = true; update_ocr_at_top = true; break;
        case 11: top = ocra_; is_phase_correct = true; update_ocr_at_top = true; break;
        case 12: top = icr_; break;
        case 13: top = ocra_; update_ocr_at_top = true; break;
        case 14: top = icr_; update_ocr_at_top = true; break;
        case 15: top = ocra_; update_ocr_at_top = true; break;
    }

    bool ocr_loaded_this_tick = false;
    bool pc_flip_after_match = false;

    if (is_phase_correct) {
        if (top == 0U) {
            tcnt_ = 0U;
            tifr_ |= (desc_.overflow_enable_mask ? desc_.overflow_enable_mask : kTov1);
            if (update_ocr_at_top || update_ocr_at_bottom) {
                ocra_ = ocra_buffer_; ocrb_ = ocrb_buffer_; ocrc_ = ocrc_buffer_; ocrd_ = ocrd_buffer_;
            }
            for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.overflow_trigger_source);
            pc_flip_after_match = true;
        } else if (counting_up_) {
            if (tcnt_ == top) {
                counting_up_ = false;
                tcnt_--;
            } else if (tcnt_ > top) {
                if (tcnt_ == 0xFFFFU) {
                    tcnt_ = 0U;
                    tifr_ |= (desc_.overflow_enable_mask ? desc_.overflow_enable_mask : kTov1);
                    for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.overflow_trigger_source);
                } else {
                    tcnt_++;
                }
            } else {
                tcnt_++;
                if (tcnt_ == top) {
                    if (update_ocr_at_top) {
                        ocra_ = ocra_buffer_; ocrb_ = ocrb_buffer_; ocrc_ = ocrc_buffer_; ocrd_ = ocrd_buffer_;
                    }
                    pc_flip_after_match = true;
                }
            }
        } else {
            if (tcnt_ == 0U) {
                counting_up_ = true;
                tcnt_++;
            } else {
                tcnt_--;
                if (tcnt_ == 0U) {
                    tifr_ |= (desc_.overflow_enable_mask ? desc_.overflow_enable_mask : kTov1);
                    if (update_ocr_at_bottom) {
                        ocra_ = ocra_buffer_; ocrb_ = ocrb_buffer_; ocrc_ = ocrc_buffer_; ocrd_ = ocrd_buffer_;
                    }
                    for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.overflow_trigger_source);
                    pc_flip_after_match = true;
                }
            }
        }
    } else {
        if (tcnt_ == top) {
            tcnt_ = 0;
            // In CTC mode (WGM 4, 12), TOV1 is set only when TOP == 0xFFFF.
            const bool is_ctc = (wgm == 4 || wgm == 12);
            if (!is_ctc || top == 0xFFFFU) {
                tifr_ |= (desc_.overflow_enable_mask ? desc_.overflow_enable_mask : kTov1);
                for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.overflow_trigger_source);
            }
            if (wgm == 12) {
                tifr_ |= (desc_.capture_enable_mask ? desc_.capture_enable_mask : kIcf1);
                for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.capture_trigger_source);
            }
            if (update_ocr_at_top) { ocra_ = ocra_buffer_; ocrb_ = ocrb_buffer_; ocrc_ = ocrc_buffer_; ocrd_ = ocrd_buffer_; ocr_loaded_this_tick = true; }
            update_pwm_pins(false); // Set pin HIGH at BOTTOM for Fast PWM non-inverting (COM=2)
        } else if (tcnt_ == 0xFFFFU) {
            // When TCNT > TOP, counter counts up to 0xFFFF and wraps to 0, setting TOV1.
            tcnt_ = 0;
            tifr_ |= (desc_.overflow_enable_mask ? desc_.overflow_enable_mask : kTov1);
            for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.overflow_trigger_source);
            if (update_ocr_at_top) { ocra_ = ocra_buffer_; ocrb_ = ocrb_buffer_; ocrc_ = ocrc_buffer_; ocrd_ = ocrd_buffer_; ocr_loaded_this_tick = true; }
            update_pwm_pins(false);
        } else {
            tcnt_++;
        }
    }

    // Matches: in Phase-Correct PWM evaluate matches at TOP/BOTTOM before flipping direction;
    // in Fast PWM allow OCRx == 0 to match on the wrap tick even when OCR was updated.
    const auto check_match = [&](u16 ocr) {
        return is_phase_correct || !ocr_loaded_this_tick || ocr == 0U;
    };
    if (check_match(ocra_) && tcnt_ == ocra_) {
        tifr_ |= (desc_.compare_a_enable_mask ? desc_.compare_a_enable_mask : kOcf1a);
        update_pwm_pins(true, CH_A);
        for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.compare_a_trigger_source);
    }
    if (check_match(ocrb_) && tcnt_ == ocrb_) {
        tifr_ |= (desc_.compare_b_enable_mask ? desc_.compare_b_enable_mask : kOcf1b);
        update_pwm_pins(true, CH_B);
        for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.compare_b_trigger_source);
    }
    if (check_match(ocrc_) && tcnt_ == ocrc_ && desc_.ocrc_address != 0) {
        if (desc_.etifr_address != 0U && desc_.etifr_ocfc_mask != 0U) {
            etifr_ |= desc_.etifr_ocfc_mask;
        } else {
            tifr_ |= (desc_.compare_c_enable_mask ? desc_.compare_c_enable_mask : kOcf1c);
        }
        update_pwm_pins(true, CH_C);
        for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.compare_c_trigger_source);
    }
    if (check_match(ocrd_) && tcnt_ == ocrd_ && desc_.ocrd_address != 0) {
        tifr_ |= kOcf1d;
        update_pwm_pins(true, CH_D);
        for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.compare_d_trigger_source);
    }

    if (pc_flip_after_match) {
        counting_up_ = !counting_up_;
    }

    // 2. Input Capture (non-ICNC polling fallback; ICNC runs at clk_IO in advance_icp_noise_canceler)
    if (pin_icp_ && (tccrb_ & desc_.icnc_mask) == 0U) {
        bool current_level = (pin_icp_->port->read(pin_icp_->port->pin_address()) & (1U << pin_icp_->bit)) != 0;
        if (!icp_initialized_) {
            last_icp_state_ = current_level;
            noise_canceler_register_ = current_level ? 1 : 0;
            noise_canceler_counter_ = 0;
            icp_initialized_ = true;
        } else {
            const bool rising_edge = (tccrb_ & desc_.ices_mask) != 0;
            if (current_level != (bool)last_icp_state_) {
                if (current_level == rising_edge) handle_input_capture();
                last_icp_state_ = current_level;
            }
        }
    }
}

void Timer16::on_event([[maybe_unused]] u64 cycle) noexcept {
    if (!bus_) return;
    sync();
    last_update_cycle_ = bus_->domain_cycles(clock_domain());
    recalculate_event();
}

u8 Timer16::read(u16 address) noexcept {
    sync();
    bool use_tc1h = (desc_.tc1h_address != 0);
    if (address == desc_.tcnt_address) {
        if (use_tc1h) { tc1h_ = static_cast<u8>(tcnt_ >> 8); }
        else { temp_ = static_cast<u8>(tcnt_ >> 8); }
        return static_cast<u8>(tcnt_ & 0xFF);
    }
    if (!use_tc1h && !desc_.is_8bit_timer1) {
        if (address == desc_.tcnt_address + 1) return temp_;
    }
    if (desc_.ocra_address != 0U && address == desc_.ocra_address) {
        if (use_tc1h) { tc1h_ = static_cast<u8>(ocra_buffer_ >> 8); }
        return static_cast<u8>(ocra_buffer_ & 0xFF);
    }
    if (!use_tc1h && !desc_.is_8bit_timer1 && desc_.ocra_address != 0U && address == desc_.ocra_address + 1) {
        return static_cast<u8>(ocra_buffer_ >> 8);
    }
    if (desc_.ocrb_address != 0U && address == desc_.ocrb_address) {
        if (use_tc1h) { tc1h_ = static_cast<u8>(ocrb_buffer_ >> 8); }
        return static_cast<u8>(ocrb_buffer_ & 0xFF);
    }
    if (!use_tc1h && !desc_.is_8bit_timer1 && desc_.ocrb_address != 0U && address == desc_.ocrb_address + 1) {
        return static_cast<u8>(ocrb_buffer_ >> 8);
    }
    if (desc_.ocrc_address != 0U && address == desc_.ocrc_address) {
        if (use_tc1h) { tc1h_ = static_cast<u8>(ocrc_buffer_ >> 8); }
        return static_cast<u8>(ocrc_buffer_ & 0xFF);
    }
    if (!use_tc1h && !desc_.is_8bit_timer1 && desc_.ocrc_address != 0U && address == desc_.ocrc_address + 1) {
        return static_cast<u8>(ocrc_buffer_ >> 8);
    }
    if (address == desc_.ocrd_address && desc_.ocrd_address != 0) {
        tc1h_ = static_cast<u8>(ocrd_buffer_ >> 8);
        return static_cast<u8>(ocrd_buffer_ & 0xFF);
    }
    if (address == desc_.icr_address) {
        if (use_tc1h) { tc1h_ = static_cast<u8>(icr_ >> 8); }
        else { temp_ = static_cast<u8>(icr_ >> 8); }
        return static_cast<u8>(icr_ & 0xFF);
    }
    if (!use_tc1h && !desc_.is_8bit_timer1 && desc_.icr_address != 0U && address == desc_.icr_address + 1) return temp_;
    if (address == desc_.tccra_address) return tccra_;
    if (address == desc_.tccrb_address) return tccrb_;
    if (address == desc_.tccrc_address) return tccrc_ & ~(desc_.foca_mask | desc_.focb_mask | desc_.focc_mask);
    if (address == desc_.tccrd_address) return tccrd_;
    if (address == desc_.tccre_address) return tccre_;
    if (address == desc_.tc1h_address) return tc1h_;
    if (address == desc_.dt1_address) return dt1_;
    if (address == desc_.timsk_address) return timsk_;
    if (address == desc_.tifr_address) return tifr_;
    if (desc_.etifr_address != 0U && address == desc_.etifr_address) return etifr_;
    if (desc_.etimsk_address != 0U && address == desc_.etimsk_address) return etimsk_;
    return 0;
}

void Timer16::write(u16 address, u8 value) noexcept {
    sync();
    bool use_tc1h = (desc_.tc1h_address != 0);
    if (address == desc_.tccra_address) { tccra_ = value; update_pin_ownership(); }
    else if (address == desc_.tccrb_address) { tccrb_ = value; update_pin_ownership(); }
    else if (address == desc_.tccrc_address) {
        tccrc_ = value;
        u8 wgm = (tccra_ & 0x03U) | ((tccrb_ & desc_.wgm12_mask) >> 1);
        bool is_non_pwm = (wgm == 0 || wgm == 4 || wgm == 12);
        if (is_non_pwm) {
            if (value & desc_.foca_mask) update_pwm_pins(true, CH_A);
            if (value & desc_.focb_mask) update_pwm_pins(true, CH_B);
            if (value & desc_.focc_mask) update_pwm_pins(true, CH_C);
        }
    }
    else if (address == desc_.tccrd_address) { tccrd_ = value; }
    else if (address == desc_.tccre_address) { tccre_ = value; }
    else if (address == desc_.tc1h_address) { tc1h_ = value; }
    else if (address == desc_.dt1_address) { dt1_ = value; }
    else if (!use_tc1h && !desc_.is_8bit_timer1 && address == desc_.tcnt_address + 1) { temp_ = value; }
    else if (address == desc_.tcnt_address) {
        if (use_tc1h) tcnt_ = (static_cast<u16>(tc1h_) << 8) | value;
        else tcnt_ = (static_cast<u16>(temp_) << 8) | value;
        cycle_accumulator_ = 0;
    }
    else if (!use_tc1h && !desc_.is_8bit_timer1 && desc_.ocra_address != 0U && address == desc_.ocra_address + 1) { temp_ = value; }
    else if (address == desc_.ocra_address) {
        u16 hv = use_tc1h ? static_cast<u16>(tc1h_) : static_cast<u16>(temp_);
        ocra_buffer_ = (hv << 8) | value;
    }
    else if (!use_tc1h && !desc_.is_8bit_timer1 && desc_.ocrb_address != 0U && address == desc_.ocrb_address + 1) { temp_ = value; }
    else if (address == desc_.ocrb_address) {
        u16 hv = use_tc1h ? static_cast<u16>(tc1h_) : static_cast<u16>(temp_);
        ocrb_buffer_ = (hv << 8) | value;
    }
    else if (!use_tc1h && !desc_.is_8bit_timer1 && desc_.ocrc_address != 0U && address == desc_.ocrc_address + 1) { temp_ = value; }
    else if (address == desc_.ocrc_address && desc_.ocrc_address != 0) {
        u16 hv = use_tc1h ? static_cast<u16>(tc1h_) : static_cast<u16>(temp_);
        ocrc_buffer_ = (hv << 8) | value;
    }
    else if (address == desc_.ocrd_address && desc_.ocrd_address != 0) {
        ocrd_buffer_ = (static_cast<u16>(tc1h_) << 8) | value;
    }
    else if (!use_tc1h && !desc_.is_8bit_timer1 && desc_.icr_address != 0U && address == desc_.icr_address + 1) { temp_ = value; }
    else if (desc_.icr_address != 0U && address == desc_.icr_address) {
        const u8 icr_wgm = desc_.is_8bit_timer1 ? 0U : static_cast<u8>((tccra_ & 0x03U) | ((tccrb_ & desc_.wgm12_mask) >> 1));
        const bool timer_stopped = desc_.is_8bit_timer1 ? ((tccra_ & 0x0FU) == 0U) : ((tccrb_ & desc_.cs_mask) == 0U);
        if (desc_.is_8bit_timer1 || timer_stopped || icr_wgm == 8U || icr_wgm == 10U || icr_wgm == 12U || icr_wgm == 14U) {
            u16 hv = use_tc1h ? static_cast<u16>(tc1h_) : static_cast<u16>(temp_);
            icr_ = (hv << 8) | value;
        }
    }
    else if (address == desc_.timsk_address) { timsk_ = value; update_interrupt_state(); }
    else if (address == desc_.tifr_address) { tifr_ &= ~value; update_interrupt_state(); }
    else if (desc_.etimsk_address != 0U && address == desc_.etimsk_address) { etimsk_ = value; update_interrupt_state(); }
    else if (desc_.etifr_address != 0U && address == desc_.etifr_address) { etifr_ &= ~value; update_interrupt_state(); }
    
    // Immediate update for OCR if not in double-buffered mode or timer is stopped (cs == 0)
    const u8 wgm = desc_.is_8bit_timer1 ? 0U : static_cast<u8>((tccra_ & 0x03U) | ((tccrb_ & desc_.wgm12_mask) >> 1));
    const bool buffered = !desc_.is_8bit_timer1 && (wgm != 0U && wgm != 4U && wgm != 12U);
    const bool is_stopped = desc_.is_8bit_timer1 ? ((tccra_ & 0x0FU) == 0U) : ((tccrb_ & desc_.cs_mask) == 0U);
    if (!buffered || is_stopped) {
        ocra_ = ocra_buffer_;
        ocrb_ = ocrb_buffer_;
        ocrc_ = ocrc_buffer_;
        ocrd_ = ocrd_buffer_;
    }
    
    recalculate_event();
}

void Timer16::recalculate_event() noexcept {
    if (!bus_) return;
    bus_->scheduler().cancel(timer16_callback, this);
    if (power_reduction_enabled()) return;
    const u8 cs = desc_.is_8bit_timer1 ? (tccra_ & 0x0FU) : (tccrb_ & desc_.cs_mask);
    if (cs == 0) return;
    u16 divisor = 0;
    if (desc_.is_8bit_timer1) {
        static constexpr u16 prescalers8[] = {
            0, 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384
        };
        divisor = prescalers8[cs];
    } else if (cs <= 5) {
        static constexpr u16 prescalers16[] = {0, 1, 8, 64, 256, 1024};
        divisor = prescalers16[cs];
    } else {
        return;
    }
    if (cycle_accumulator_ >= divisor) {
        cycle_accumulator_ %= divisor;
    }
    const u64 delay = divisor - cycle_accumulator_;
    bus_->scheduler().schedule(delay, timer16_callback, this);
}

void Timer16::connect_analog_comparator(AnalogComparator& ac) noexcept {
    ac.connect_timer_input_capture(*this);
}

void Timer16::advance_icp_noise_canceler(u64 clk_io_cycles) noexcept {
    if ((tccrb_ & desc_.icnc_mask) == 0U || clk_io_cycles == 0U) return;
    bool current_level = false;
    if (icp_override_active_) {
        current_level = icp_override_level_;
    } else if (pin_icp_) {
        current_level = (pin_icp_->port->read(pin_icp_->port->pin_address()) & (1U << pin_icp_->bit)) != 0;
    } else {
        return;
    }
    if (!icp_initialized_) {
        last_icp_state_ = current_level ? 1U : 0U;
        noise_canceler_register_ = current_level ? 1U : 0U;
        noise_canceler_counter_ = 0U;
        icp_initialized_ = true;
        return;
    }
    if (current_level == ((noise_canceler_register_ & 1U) != 0U)) {
        const u64 next_count = static_cast<u64>(noise_canceler_counter_) + clk_io_cycles;
        noise_canceler_counter_ = (next_count >= 4U) ? 4U : static_cast<u8>(next_count);
    } else {
        noise_canceler_register_ = current_level ? 1U : 0U;
        noise_canceler_counter_ = (clk_io_cycles >= 4U) ? 4U : static_cast<u8>(clk_io_cycles);
    }
    if (noise_canceler_counter_ >= 4U) {
        const bool edge_level = (noise_canceler_register_ & 1U) != 0U;
        const bool rising_edge = (tccrb_ & desc_.ices_mask) != 0U;
        if (edge_level != (last_icp_state_ != 0U)) {
            if (edge_level == rising_edge) {
                handle_input_capture();
            }
            last_icp_state_ = edge_level ? 1U : 0U;
        }
        noise_canceler_counter_ = 0U;
        icp_override_active_ = false;
    }
}

void Timer16::notify_input_capture(bool high) noexcept {
    sync();
    icp_override_active_ = true;
    icp_override_level_ = high;
    if ((tccrb_ & desc_.icnc_mask) != 0U) {
        if (!icp_initialized_) {
            last_icp_state_ = high ? 0U : 1U;
            icp_initialized_ = true;
        }
        noise_canceler_register_ = high ? 1U : 0U;
        noise_canceler_counter_ = 1U;
        return;
    }
    const bool rising_edge = (tccrb_ & desc_.ices_mask) != 0U;
    if (!icp_initialized_ || high != (last_icp_state_ != 0U)) {
        if (high == rising_edge) {
            handle_input_capture();
        }
        last_icp_state_ = high ? 1U : 0U;
        icp_initialized_ = true;
    }
    icp_override_active_ = false;
}

void Timer16::handle_input_capture() noexcept {
    // Per AVR datasheet: when ICRn is used as TOP (WGM modes 8, 10, 12, 14),
    // ICPn is disconnected and the input capture function is disabled.
    if (!desc_.is_8bit_timer1) {
        const u8 wgm = static_cast<u8>((tccra_ & 0x03U) | ((tccrb_ & desc_.wgm12_mask) >> 1));
        if (wgm == 8U || wgm == 10U || wgm == 12U || wgm == 14U) {
            return;
        }
    }
    icr_ = tcnt_;
    tifr_ |= (desc_.capture_enable_mask ? desc_.capture_enable_mask : kIcf1);
    update_interrupt_state();
    for (auto* adc : adc_auto_triggers_) adc->notify_auto_trigger(desc_.capture_trigger_source);
}

bool Timer16::on_external_pin_change(u16 address, u8 bit, PinLevel level) noexcept {
    if (pin_icp_ && (address == pin_icp_->port->pin_address() || address == pin_icp_->port->port_address()) && bit == pin_icp_->bit) {
        notify_input_capture(level == PinLevel::high);
        return true;
    }
    if (pin_t1_ && (address == pin_t1_->port->pin_address() || address == pin_t1_->port->port_address()) && bit == pin_t1_->bit) {
        bool high = (level == PinLevel::high);
        u8 cs = tccrb_ & desc_.cs_mask;
        if (cs == 6 && last_t1_state_ == 1 && !high) { // Falling edge
            sync();
            perform_tick();
            update_interrupt_state();
        } else if (cs == 7 && last_t1_state_ == 0 && high) { // Rising edge
            sync();
            perform_tick();
            update_interrupt_state();
        }
        last_t1_state_ = high ? 1 : 0;
        return true;
    }
    return false;
}

void Timer16::update_pin_ownership() noexcept {
    if (!pin_mux_) return;

    auto update_ownership = [&](const std::optional<BoundPin>& pin, u8 com) {
        if (!pin) return;
        if (com != 0) {
            pin_mux_->claim_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer);
        } else {
            pin_mux_->release_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer);
        }
    };

    update_ownership(pin_a_, (tccra_ >> 6) & 0x03);
    update_ownership(pin_b_, (tccra_ >> 4) & 0x03);
    update_ownership(pin_c_, (tccra_ >> 2) & 0x03);
    if (pin_d_) {
        u8 comd = 0;
        if (desc_.tccrd_address != 0) {
            comd = (tccrc_ >> 4U) & 0x03U; // COM1D[1:0] in TCCR1C bits 5:4
        }
        if (comd != 0) {
            pin_mux_->claim_pin_by_address(pin_d_->port->port_address(), pin_d_->bit, PinOwner::timer);
        } else {
            pin_mux_->release_pin_by_address(pin_d_->port->port_address(), pin_d_->bit, PinOwner::timer);
        }
    }
}

void Timer16::update_pwm_pins(bool is_match, u8 channel_mask) noexcept {
    if (!pin_mux_) return;
    u8 wgm = (tccra_ & 0x03U) | ((tccrb_ & desc_.wgm12_mask) >> 1);
    bool is_phase_correct = (wgm >= 1 && wgm <= 3) || (wgm >= 8 && wgm <= 11);
    bool is_non_pwm = (wgm == 0 || wgm == 4 || wgm == 12);
    [[maybe_unused]] bool is_fast_pwm = (wgm >= 5 && wgm <= 7) || (wgm >= 13 && wgm <= 15);

    const u8 dt1h = (desc_.dt1_address != 0U) ? static_cast<u8>((dt1_ >> 4U) & 0x0FU) : 0U;
    auto drive_pin_dt = [&](const std::optional<BoundPin>& pin, bool level, u8& dt_cnt) {
        if (!pin) return;
        if (dt1h > 0U && level) {
            const auto st = pin_mux_->get_state_by_address(pin->port->port_address(), pin->bit);
            if (!st.drive_level) {
                dt_cnt = dt1h;
                pin_mux_->update_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer, true, false);
                return;
            }
        }
        dt_cnt = 0U;
        pin_mux_->update_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer, true, level);
    };

    auto update_pin = [&](const std::optional<BoundPin>& pin, u8 com, u16 ocr, u8& dt_cnt) {
        if (!pin || com == 0) {
            return;
        }

        if (is_non_pwm) {
            if (!is_match) return;
            if (com == 1) {
                auto state = pin_mux_->get_state_by_address(pin->port->port_address(), pin->bit);
                pin_mux_->update_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer, true, !state.drive_level);
            } else if (com == 2) {
                pin_mux_->update_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer, true, false);
            } else if (com == 3) {
                pin_mux_->update_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer, true, true);
            }
            return;
        }

        bool new_level = false;

        if (com == 1) {
            if (is_match) {
                auto state = pin_mux_->get_state_by_address(pin->port->port_address(), pin->bit);
                new_level = !state.drive_level;
                pin_mux_->update_pin_by_address(pin->port->port_address(), pin->bit, PinOwner::timer, true, new_level);
            }
            return;
        }

        if (is_phase_correct) {
            const u16 pc_top = (wgm == 1) ? 0x00FFU
                : (wgm == 2) ? 0x01FFU
                : (wgm == 3) ? 0x03FFU
                : (wgm == 8 || wgm == 10) ? icr_
                : (wgm == 9 || wgm == 11) ? ocra_
                : 0xFFFFU;
            if (ocr == 0U) {
                new_level = (com == 3);
            } else if (ocr >= pc_top) {
                new_level = (com == 2);
            } else {
                new_level = (com == 2)
                    ? (tcnt_ < ocr) || (!counting_up_ && tcnt_ == ocr)
                    : (tcnt_ > ocr) || (counting_up_ && tcnt_ == ocr);
            }
            drive_pin_dt(pin, new_level, dt_cnt);
        } else {
            new_level = (com == 2) ? (tcnt_ < ocr) : (tcnt_ >= ocr);
            drive_pin_dt(pin, new_level, dt_cnt);
        }
    };
    if (channel_mask & CH_A) update_pin(pin_a_, (tccra_ >> 6) & 0x03, ocra_, dt_a_);
    if (channel_mask & CH_B) update_pin(pin_b_, (tccra_ >> 4) & 0x03, ocrb_, dt_b_);
    if (channel_mask & CH_C) update_pin(pin_c_, (tccra_ >> 2) & 0x03, ocrc_, dt_c_);
    if (channel_mask & CH_D) update_pin(pin_d_, (tccrc_ >> 4) & 0x03, ocrd_, dt_d_);
}

bool Timer16::pending_interrupt_request(InterruptRequest& request) const noexcept {
    const u8 ic_mask = desc_.capture_enable_mask ? desc_.capture_enable_mask : kIcf1;
    const u8 oa_mask = desc_.compare_a_enable_mask ? desc_.compare_a_enable_mask : kOcf1a;
    const u8 ob_mask = desc_.compare_b_enable_mask ? desc_.compare_b_enable_mask : kOcf1b;
    const u8 oc_mask = desc_.compare_c_enable_mask ? desc_.compare_c_enable_mask : kOcf1c;
    const u8 ov_mask = desc_.overflow_enable_mask ? desc_.overflow_enable_mask : kTov1;
    if (desc_.capture_vector_index != 0U && (tifr_ & ic_mask) && (timsk_ & ic_mask)) { request = {desc_.capture_vector_index, 0}; return true; }
    if (desc_.compare_a_vector_index != 0U && (tifr_ & oa_mask) && (timsk_ & oa_mask)) { request = {desc_.compare_a_vector_index, 0}; return true; }
    if (desc_.compare_b_vector_index != 0U && (tifr_ & ob_mask) && (timsk_ & ob_mask)) { request = {desc_.compare_b_vector_index, 0}; return true; }
    if (desc_.compare_c_vector_index != 0U) {
        if (desc_.etifr_address != 0U && desc_.etifr_ocfc_mask != 0U) {
            if ((etifr_ & desc_.etifr_ocfc_mask) && (etimsk_ & desc_.etifr_ocfc_mask)) { request = {desc_.compare_c_vector_index, 0}; return true; }
        } else if ((tifr_ & oc_mask) && (timsk_ & oc_mask)) { request = {desc_.compare_c_vector_index, 0}; return true; }
    }
    if (desc_.compare_d_vector_index != 0U && (tifr_ & kOcf1d) && (timsk_ & kOcie1d)) { request = {desc_.compare_d_vector_index, 0}; return true; }
    if (desc_.overflow_vector_index != 0U && (tifr_ & ov_mask) && (timsk_ & ov_mask)) { request = {desc_.overflow_vector_index, 0}; return true; }
    return false;
}

bool Timer16::consume_interrupt_request(InterruptRequest& request) noexcept {
    const u8 ic_mask = desc_.capture_enable_mask ? desc_.capture_enable_mask : kIcf1;
    const u8 oa_mask = desc_.compare_a_enable_mask ? desc_.compare_a_enable_mask : kOcf1a;
    const u8 ob_mask = desc_.compare_b_enable_mask ? desc_.compare_b_enable_mask : kOcf1b;
    const u8 oc_mask = desc_.compare_c_enable_mask ? desc_.compare_c_enable_mask : kOcf1c;
    const u8 ov_mask = desc_.overflow_enable_mask ? desc_.overflow_enable_mask : kTov1;
    bool consumed = false;
    if (desc_.capture_vector_index != 0U && request.vector_index == desc_.capture_vector_index && (tifr_ & ic_mask) && (timsk_ & ic_mask)) {
        tifr_ &= static_cast<u8>(~ic_mask); consumed = true;
    } else if (desc_.compare_a_vector_index != 0U && request.vector_index == desc_.compare_a_vector_index && (tifr_ & oa_mask) && (timsk_ & oa_mask)) {
        tifr_ &= static_cast<u8>(~oa_mask); consumed = true;
    } else if (desc_.compare_b_vector_index != 0U && request.vector_index == desc_.compare_b_vector_index && (tifr_ & ob_mask) && (timsk_ & ob_mask)) {
        tifr_ &= static_cast<u8>(~ob_mask); consumed = true;
    } else if (desc_.compare_c_vector_index != 0U && request.vector_index == desc_.compare_c_vector_index && desc_.etifr_address != 0U && desc_.etifr_ocfc_mask != 0U && (etifr_ & desc_.etifr_ocfc_mask) && (etimsk_ & desc_.etifr_ocfc_mask)) {
        etifr_ &= static_cast<u8>(~desc_.etifr_ocfc_mask); consumed = true;
    } else if (desc_.compare_c_vector_index != 0U && request.vector_index == desc_.compare_c_vector_index && desc_.etifr_address == 0U && (tifr_ & oc_mask) && (timsk_ & oc_mask)) {
        tifr_ &= static_cast<u8>(~oc_mask); consumed = true;
    } else if (desc_.compare_d_vector_index != 0U && request.vector_index == desc_.compare_d_vector_index && (tifr_ & kOcf1d) && (timsk_ & kOcie1d)) {
        tifr_ &= static_cast<u8>(~kOcf1d); consumed = true;
    } else if (desc_.overflow_vector_index != 0U && request.vector_index == desc_.overflow_vector_index && (tifr_ & ov_mask) && (timsk_ & ov_mask)) {
        tifr_ &= static_cast<u8>(~ov_mask); consumed = true;
    }
    if (consumed) update_interrupt_state();
    return consumed;
}

bool Timer16::power_reduction_enabled() const noexcept {
    if (!bus_ || desc_.pr_address == 0U || desc_.pr_bit == 0xFFU) {
        return false;
    }
    return (bus_->read_data(desc_.pr_address) & (1U << desc_.pr_bit)) != 0;
}

void Timer16::on_power_state_change() noexcept {
    recalculate_event();
}

void Timer16::update_interrupt_state() noexcept {
    InterruptRequest req{};
    set_interrupt_pending(pending_interrupt_request(req));
}

} // namespace vioavr::core
