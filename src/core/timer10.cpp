#include "vioavr/core/timer10.hpp"
#include "vioavr/core/adc.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/memory_bus.hpp"
#include <iostream>

namespace vioavr::core {

Timer10::Timer10(std::string_view name, const Timer10Descriptor& desc) noexcept
    : name_(name), desc_(desc)
{
    u8 count = 0;
    if (desc.tcnt_address) ranges_[count++] = {desc.tcnt_address, desc.tcnt_address};
    if (desc.tc4h_address) ranges_[count++] = {desc.tc4h_address, desc.tc4h_address};
    if (desc.ocra_address) ranges_[count++] = {desc.ocra_address, desc.ocra_address};
    if (desc.ocrb_address) ranges_[count++] = {desc.ocrb_address, desc.ocrb_address};
    if (desc.ocrc_address) ranges_[count++] = {desc.ocrc_address, desc.ocrc_address};
    if (desc.ocrd_address) ranges_[count++] = {desc.ocrd_address, desc.ocrd_address};
    if (desc.tccra_address) ranges_[count++] = {desc.tccra_address, desc.tccra_address};
    if (desc.tccrb_address) ranges_[count++] = {desc.tccrb_address, desc.tccrb_address};
    if (desc.tccrc_address) ranges_[count++] = {desc.tccrc_address, desc.tccrc_address};
    if (desc.tccrd_address) ranges_[count++] = {desc.tccrd_address, desc.tccrd_address};
    if (desc.tccre_address) ranges_[count++] = {desc.tccre_address, desc.tccre_address};
    if (desc.dt4_address) ranges_[count++] = {desc.dt4_address, desc.dt4_address};
    if (desc.timsk_address) ranges_[count++] = {desc.timsk_address, desc.timsk_address};
    if (desc.tifr_address) ranges_[count++] = {desc.tifr_address, desc.tifr_address};
    if (desc.pllcsr_address) ranges_[count++] = {desc.pllcsr_address, desc.pllcsr_address};
    if (desc.pllfrq_address) ranges_[count++] = {desc.pllfrq_address, desc.pllfrq_address};
    ranges_count_ = count;
}

std::string_view Timer10::name() const noexcept { return name_; }

std::span<const AddressRange> Timer10::mapped_ranges() const noexcept {
    return {ranges_.data(), ranges_count_};
}

void Timer10::reset() noexcept {
    tcnt_ = 0;
    tc4h_ = 0;
    tccra_ = desc_.tccra_reset;
    tccrb_ = desc_.tccrb_reset;
    tccrc_ = desc_.tccrc_reset;
    tccrd_ = desc_.tccrd_reset;
    tccre_ = desc_.tccre_reset;
    ocra_ = ocrb_ = ocrc_ = ocrd_ = 0;
    ocra_buf_ = ocrb_buf_ = ocrc_buf_ = ocrd_buf_ = 0;
        dt4_ = 0;
    timsk_ = 0;
    tifr_ = 0;
    dt_a_ = 0; dt_a_neg_ = 0;
    dt_b_ = 0; dt_b_neg_ = 0;
    dt_d_ = 0; dt_d_neg_ = 0;
    target_a_ = false; target_a_neg_ = false;
    target_b_ = false; target_b_neg_ = false;
    target_d_ = false; target_d_neg_ = false;
    clock_ratio_ = 1;
    cycle_accumulator_ = 0;
    pll_enabled_ = false;
    pllcsr_ = 0;
    pllfrq_ = 0;
    pll_locked_ = false;
    pll_lock_counter_ = 0;
    up_direction_ = true;
    update_interrupt_pending();
}

void Timer10::tick(u64 elapsed_cycles) noexcept {
    if (power_reduction_enabled()) return;

    // PLL lock delay: when PLLE is set (bit 1), simulate lock after ~100 cycles
    if (pllcsr_ & 0x02U) {
        if (!pll_locked_) {
            if (pll_lock_counter_ == 0) {
                pll_lock_counter_ = 100;
            } else if (elapsed_cycles >= pll_lock_counter_) {
                pll_lock_counter_ = 0;
                pll_locked_ = true;
            } else {
                pll_lock_counter_ -= elapsed_cycles;
            }
        }
    } else {
        pll_locked_ = false;
        pll_lock_counter_ = 0;
    }

    u64 timer_ticks = elapsed_cycles * clock_ratio_;

    const u8 cs = tccrb_ & desc_.cs_mask;
    if (cs == 0) return;
    if (cs <= 15) {
        static const u16 prescalers[16] = {
            0, 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384
        };
        const u16 divisor = prescalers[cs];
        cycle_accumulator_ += timer_ticks;
        u64 ticks = cycle_accumulator_ / divisor;
        cycle_accumulator_ %= divisor;
        for (u64 i = 0; i < ticks; ++i) {
            perform_tick();
        }
    }
}

u8 Timer10::read(u16 address) noexcept {
    if (desc_.tcnt_address != 0U && address == desc_.tcnt_address) { tc4h_ = static_cast<u8>((tcnt_ >> 8U) & 0x03U); return static_cast<u8>(tcnt_ & 0xFFU); }
    if (desc_.tc4h_address != 0U && address == desc_.tc4h_address) return tc4h_;
    if (desc_.ocra_address != 0U && address == desc_.ocra_address) return ocra_buf_ & 0xFFU;
    if (desc_.ocrb_address != 0U && address == desc_.ocrb_address) return ocrb_buf_ & 0xFFU;
    if (desc_.ocrc_address != 0U && address == desc_.ocrc_address) return ocrc_buf_ & 0xFFU;
    if (desc_.ocrd_address != 0U && address == desc_.ocrd_address) return ocrd_buf_ & 0xFFU;
    if (desc_.tccra_address != 0U && address == desc_.tccra_address) return tccra_;
    if (desc_.tccrb_address != 0U && address == desc_.tccrb_address) return tccrb_;
    if (desc_.tccrc_address != 0U && address == desc_.tccrc_address) return tccrc_;
    if (desc_.tccrd_address != 0U && address == desc_.tccrd_address) return tccrd_;
    if (desc_.tccre_address != 0U && address == desc_.tccre_address) return tccre_;
    if (desc_.dt4_address != 0U && address == desc_.dt4_address) return dt4_;
    if (desc_.timsk_address != 0U && address == desc_.timsk_address) return timsk_;
    if (desc_.tifr_address != 0U && address == desc_.tifr_address) return tifr_;
    if (desc_.pllfrq_address != 0U && address == desc_.pllfrq_address) return pllfrq_;
    if (desc_.pllcsr_address != 0U && address == desc_.pllcsr_address) {
        // Advance PLL lock counter on each read (works in both JIT and interpreter paths)
        if (pll_lock_counter_ > 0 && !pll_locked_) {
            if (pll_lock_counter_ <= 5) {
                pll_lock_counter_ = 0;
                pll_locked_ = true;
            } else {
                pll_lock_counter_ -= 5; // ~5 cycles per IN op
            }
        }
        u8 val = static_cast<u8>((pllcsr_ & 0xF6U) | (pll_locked_ ? 0x01U : 0x00U));
        return val;
    }
    return 0;
}

void Timer10::write(u16 address, u8 value) noexcept {
    if (desc_.tc4h_address != 0U && address == desc_.tc4h_address) {
        tc4h_ = value & 0x03U;
    } else if (desc_.tcnt_address != 0U && address == desc_.tcnt_address) {
        tcnt_ = (static_cast<u16>(tc4h_) << 8) | value;
    } else if (desc_.ocra_address != 0U && address == desc_.ocra_address) {
        ocra_buf_ = (static_cast<u16>(tc4h_) << 8) | value;
        if (!(tccra_ & 0x02U) || (tccrb_ & desc_.cs_mask) == 0U) ocra_ = ocra_buf_; // PWM4A is TCCR4A bit 1
    } else if (desc_.ocrb_address != 0U && address == desc_.ocrb_address) {
        ocrb_buf_ = (static_cast<u16>(tc4h_) << 8) | value;
        if (!(tccra_ & 0x01U) || (tccrb_ & desc_.cs_mask) == 0U) ocrb_ = ocrb_buf_; // PWM4B is TCCR4A bit 0
    } else if (desc_.ocrc_address != 0U && address == desc_.ocrc_address) {
        ocrc_buf_ = (static_cast<u16>(tc4h_) << 8) | value;
        ocrc_ = ocrc_buf_;
    } else if (desc_.ocrd_address != 0U && address == desc_.ocrd_address) {
        ocrd_buf_ = (static_cast<u16>(tc4h_) << 8) | value;
        if (!(tccrc_ & 0x01U) || (tccrb_ & desc_.cs_mask) == 0U) ocrd_ = ocrd_buf_; // PWM4D is TCCR4C bit 0
    } else if (desc_.tccra_address != 0U && address == desc_.tccra_address) {
        tccra_ = value;
    } else if (desc_.tccrb_address != 0U && address == desc_.tccrb_address) {
        tccrb_ = value;
    } else if (desc_.tccrc_address != 0U && address == desc_.tccrc_address) {
        tccrc_ = value;
    } else if (desc_.tccrd_address != 0U && address == desc_.tccrd_address) {
        tccrd_ = value;
    } else if (desc_.tccre_address != 0U && address == desc_.tccre_address) {
        tccre_ = value;
    } else if (desc_.dt4_address != 0U && address == desc_.dt4_address) {
        dt4_ = value;
    } else if (desc_.timsk_address != 0U && address == desc_.timsk_address) {
        timsk_ = value;
        update_interrupt_pending();
    } else if (desc_.tifr_address != 0U && address == desc_.tifr_address) {
        tifr_ &= ~value;
        update_interrupt_pending();
    } else if (desc_.pllfrq_address != 0U && address == desc_.pllfrq_address) {
        pllfrq_ = value;
        const u8 plltm = (value >> 4U) & 0x03U;
        // ATmega32U4 PLLFRQ.PLLTM: 00=off, 01=96MHz(6x), 10=64MHz(4x), 11=48MHz(3x) @ 16MHz
        // Gated by PLLCSR.PLLE (bit 1).
        static constexpr u8 kRatio[4] = {1U, 6U, 4U, 3U};
        pll_enabled_ = (plltm != 0U) && ((pllcsr_ & 0x02U) != 0U);
        clock_ratio_ = pll_enabled_ ? kRatio[plltm] : 1U;
    } else if (desc_.pllcsr_address != 0U && address == desc_.pllcsr_address) {
        pllcsr_ = value;
        if (desc_.pllfrq_address == 0U) {
            // ATtiny85/classic Timer10 uses PLLCSR.PCKE (bit 2) gated by PLLE (bit 1)
            pll_enabled_ = ((value & 0x06U) == 0x06U);
            clock_ratio_ = pll_enabled_ ? 8U : 1U;
        } else {
            const u8 plltm = (pllfrq_ >> 4U) & 0x03U;
            static constexpr u8 kRatio[4] = {1U, 6U, 4U, 3U};
            pll_enabled_ = (plltm != 0U) && ((value & 0x02U) != 0U);
            clock_ratio_ = pll_enabled_ ? kRatio[plltm] : 1U;
        }
        if (value & 0x02U) { // PLLE set
            if (!pll_locked_) {
                // Start lock delay counter; will complete on read() or subsequent tick()
                if (pll_lock_counter_ == 0) pll_lock_counter_ = 100;
            }
        } else { // PLLE cleared → reset lock state
            pll_locked_ = false;
            pll_lock_counter_ = 0;
        }
    }
}

bool Timer10::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if (desc_.compare_a_vector_index != 0U && (tifr_ & 0x40U) && (timsk_ & 0x40U)) { request = {desc_.compare_a_vector_index, 0U}; return true; }
    if (desc_.compare_b_vector_index != 0U && (tifr_ & 0x20U) && (timsk_ & 0x20U)) { request = {desc_.compare_b_vector_index, 0U}; return true; }
    if (desc_.compare_d_vector_index != 0U && (tifr_ & 0x80U) && (timsk_ & 0x80U)) { request = {desc_.compare_d_vector_index, 0U}; return true; }
    if (desc_.overflow_vector_index != 0U && (tifr_ & 0x04U) && (timsk_ & 0x04U)) { request = {desc_.overflow_vector_index, 0U}; return true; }
    return false;
}

bool Timer10::consume_interrupt_request(InterruptRequest& request) noexcept {
    if (desc_.compare_a_vector_index != 0U && request.vector_index == desc_.compare_a_vector_index && (tifr_ & 0x40U) && (timsk_ & 0x40U)) { tifr_ &= 0xBFU; update_interrupt_pending(); return true; }
    if (desc_.compare_b_vector_index != 0U && request.vector_index == desc_.compare_b_vector_index && (tifr_ & 0x20U) && (timsk_ & 0x20U)) { tifr_ &= 0xDFU; update_interrupt_pending(); return true; }
    if (desc_.compare_d_vector_index != 0U && request.vector_index == desc_.compare_d_vector_index && (tifr_ & 0x80U) && (timsk_ & 0x80U)) { tifr_ &= 0x7FU; update_interrupt_pending(); return true; }
    if (desc_.overflow_vector_index != 0U && request.vector_index == desc_.overflow_vector_index && (tifr_ & 0x04U) && (timsk_ & 0x04U)) { tifr_ &= 0xFBU; update_interrupt_pending(); return true; }
    return false;
}

ClockDomain Timer10::clock_domain() const noexcept { return ClockDomain::cpu; }

void Timer10::connect_compare_output_a(GpioPort& port, u8 bit) noexcept { pin_a_ = {&port, bit}; }
void Timer10::connect_compare_output_a_inverted(GpioPort& port, u8 bit) noexcept { pin_a_neg_ = {&port, bit}; }
void Timer10::connect_compare_output_b(GpioPort& port, u8 bit) noexcept { pin_b_ = {&port, bit}; }
void Timer10::connect_compare_output_b_inverted(GpioPort& port, u8 bit) noexcept { pin_b_neg_ = {&port, bit}; }
void Timer10::connect_compare_output_d(GpioPort& port, u8 bit) noexcept { pin_d_ = {&port, bit}; }
void Timer10::connect_compare_output_d_inverted(GpioPort& port, u8 bit) noexcept { pin_d_neg_ = {&port, bit}; }
void Timer10::connect_adc_auto_trigger(Adc& adc) noexcept { adc_ = &adc; }

bool Timer10::power_reduction_enabled() const noexcept {
    if (bus_ && desc_.pr_address != 0U && desc_.pr_bit != 0xFFU) {
        return (bus_->read_data(desc_.pr_address) & (1U << desc_.pr_bit)) != 0U;
    }
    return false;
}

void Timer10::update_interrupt_pending() noexcept {
    InterruptRequest req{};
    set_interrupt_pending(pending_interrupt_request(req));
}

void Timer10::perform_tick() noexcept {
    // Process dead-time counters
    if (dt_a_ > 0 && --dt_a_ == 0) apply_pin_level(pin_a_, true);
    if (dt_a_neg_ > 0 && --dt_a_neg_ == 0) apply_pin_level(pin_a_neg_, true);
    if (dt_b_ > 0 && --dt_b_ == 0) apply_pin_level(pin_b_, true);
    if (dt_b_neg_ > 0 && --dt_b_neg_ == 0) apply_pin_level(pin_b_neg_, true);
    if (dt_d_ > 0 && --dt_d_ == 0) apply_pin_level(pin_d_, true);
    if (dt_d_neg_ > 0 && --dt_d_neg_ == 0) apply_pin_level(pin_d_neg_, true);

    u8 wgm = tccrd_ & 0x03U;
    bool pfc = (wgm == 1);

    bool loaded_buffers = false;
    bool flip_after_match = false;
    if (pfc && ocrc_ == 0U) {
        tcnt_ = 0U;
        handle_overflow();
        ocra_ = ocra_buf_;
        ocrb_ = ocrb_buf_;
        ocrd_ = ocrd_buf_;
        loaded_buffers = true;
    } else {
        if (up_direction_) {
            tcnt_ = (tcnt_ + 1) & 0x3FFU;
        } else {
            tcnt_ = (tcnt_ - 1) & 0x3FFU;
        }

        if (up_direction_ && tcnt_ >= ocrc_) {
            if (pfc) {
                flip_after_match = true;
            } else {
                handle_overflow();
                tcnt_ = 0;
                ocra_ = ocra_buf_;
                ocrb_ = ocrb_buf_;
                ocrd_ = ocrd_buf_;
                loaded_buffers = true;
            }
        } else if (!up_direction_ && tcnt_ == 0) {
            handle_overflow(); // In PFC, overflow is hit at BOTTOM
            ocra_ = ocra_buf_;
            ocrb_ = ocrb_buf_;
            ocrd_ = ocrd_buf_;
            loaded_buffers = true;
            flip_after_match = true;
        }
    }

    if (!loaded_buffers) {
        if (tcnt_ == ocra_) handle_compare_match_a();
        if (tcnt_ == ocrb_) handle_compare_match_b();
        if (tcnt_ == ocrd_) handle_compare_match_d();
    } else {
        // Evaluate OCR4x == 0 at BOTTOM in both Fast PWM and PFC PWM.
        if (ocra_ == 0U) handle_compare_match_a();
        if (ocrb_ == 0U) handle_compare_match_b();
        if (ocrd_ == 0U) handle_compare_match_d();
    }
    if (flip_after_match) {
        up_direction_ = !up_direction_;
    }
}

void Timer10::apply_pin_level(std::optional<BoundPin> pin, bool high) noexcept {
    if (!pin) return;
    u16 addr = pin->port->port_address();
    u8 current = pin->port->read(addr);
    if (high) pin->port->write(addr, static_cast<u8>(current | (1 << pin->bit)));
    else pin->port->write(addr, static_cast<u8>(current & ~(1 << pin->bit)));
}

void Timer10::handle_compare_match_a() noexcept {
    tifr_ |= 0x40U;
    update_interrupt_pending();
    if (adc_) adc_->notify_auto_trigger(desc_.compare_a_trigger_source);
    u8 com = (tccra_ >> 6) & 0x03;
    if (com == 1) { // Toggle
        if (pin_a_) {
            const bool cur = (pin_a_->port->read(pin_a_->port->port_address()) & (1U << pin_a_->bit)) != 0U;
            apply_pin_level(pin_a_, !cur);
            apply_pin_level(pin_a_neg_, cur);
        }
    } else if (com == 2) { // Non-inverting
        if (up_direction_) {
            apply_pin_level(pin_a_, false);
            u8 delay = static_cast<u8>((dt4_ & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_a_neg_, true);
            else dt_a_neg_ = delay;
        } else {
            apply_pin_level(pin_a_neg_, false);
            u8 delay = static_cast<u8>(((dt4_ >> 4U) & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_a_, true);
            else dt_a_ = delay;
        }
    } else if (com == 3) { // Inverting
        if (up_direction_) {
            apply_pin_level(pin_a_neg_, false);
            u8 delay = static_cast<u8>(((dt4_ >> 4U) & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_a_, true);
            else dt_a_ = delay;
        } else {
            apply_pin_level(pin_a_, false);
            u8 delay = static_cast<u8>((dt4_ & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_a_neg_, true);
            else dt_a_neg_ = delay;
        }
    }
}

void Timer10::handle_compare_match_b() noexcept {
    tifr_ |= 0x20U;
    update_interrupt_pending();
    if (adc_) adc_->notify_auto_trigger(desc_.compare_b_trigger_source);
    u8 com = (tccra_ >> 4) & 0x03;
    if (com == 1) { // Toggle
        if (pin_b_) {
            const bool cur = (pin_b_->port->read(pin_b_->port->port_address()) & (1U << pin_b_->bit)) != 0U;
            apply_pin_level(pin_b_, !cur);
            apply_pin_level(pin_b_neg_, cur);
        }
    } else if (com == 2) {
        if (up_direction_) {
            apply_pin_level(pin_b_, false);
            u8 delay = static_cast<u8>((dt4_ & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_b_neg_, true);
            else dt_b_neg_ = delay;
        } else {
            apply_pin_level(pin_b_neg_, false);
            u8 delay = static_cast<u8>(((dt4_ >> 4U) & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_b_, true);
            else dt_b_ = delay;
        }
    } else if (com == 3) {
        if (up_direction_) {
            apply_pin_level(pin_b_neg_, false);
            u8 delay = static_cast<u8>(((dt4_ >> 4U) & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_b_, true);
            else dt_b_ = delay;
        } else {
            apply_pin_level(pin_b_, false);
            u8 delay = static_cast<u8>((dt4_ & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_b_neg_, true);
            else dt_b_neg_ = delay;
        }
    }
}

void Timer10::handle_compare_match_d() noexcept {
    tifr_ |= 0x80U;
    update_interrupt_pending();
    if (adc_) adc_->notify_auto_trigger(desc_.compare_d_trigger_source);
    u8 com = (tccrc_ >> 2) & 0x03U; // COM4D is TCCR4C bits 3:2
    if (com == 1) { // Toggle
        if (pin_d_) {
            const bool cur = (pin_d_->port->read(pin_d_->port->port_address()) & (1U << pin_d_->bit)) != 0U;
            apply_pin_level(pin_d_, !cur);
            apply_pin_level(pin_d_neg_, cur);
        }
    } else if (com == 2) {
        if (up_direction_) {
            apply_pin_level(pin_d_, false);
            u8 delay = static_cast<u8>((dt4_ & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_d_neg_, true);
            else dt_d_neg_ = delay;
        } else {
            apply_pin_level(pin_d_neg_, false);
            u8 delay = static_cast<u8>(((dt4_ >> 4U) & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_d_, true);
            else dt_d_ = delay;
        }
    } else if (com == 3) {
        if (up_direction_) {
            apply_pin_level(pin_d_neg_, false);
            u8 delay = static_cast<u8>(((dt4_ >> 4U) & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_d_, true);
            else dt_d_ = delay;
        } else {
            apply_pin_level(pin_d_, false);
            u8 delay = static_cast<u8>((dt4_ & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_d_neg_, true);
            else dt_d_neg_ = delay;
        }
    }
}

void Timer10::handle_overflow() noexcept {
    tifr_ |= 0x04U;
    update_interrupt_pending();
    if (adc_) adc_->notify_auto_trigger(desc_.overflow_trigger_source);
    
    u8 wgm = tccrd_ & 0x03U;
    if (wgm != 1) { // Not Phase Correct -> Fast PWM pins set at BOTTOM/TOP
        // OC4A Logic
        u8 com_a = (tccra_ >> 6) & 0x03;
        if (com_a == 2) { // Non-inverting
            apply_pin_level(pin_a_neg_, false);
            u8 delay = static_cast<u8>(((dt4_ >> 4U) & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_a_, true);
            else dt_a_ = delay;
        } else if (com_a == 3) { // Inverting
            apply_pin_level(pin_a_, false);
            u8 delay = static_cast<u8>((dt4_ & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_a_neg_, true);
            else dt_a_neg_ = delay;
        }

        // OC4B Logic
        u8 com_b = (tccra_ >> 4) & 0x03;
        if (com_b == 2) {
            apply_pin_level(pin_b_neg_, false);
            u8 delay = static_cast<u8>(((dt4_ >> 4U) & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_b_, true);
            else dt_b_ = delay;
        } else if (com_b == 3) {
            apply_pin_level(pin_b_, false);
            u8 delay = static_cast<u8>((dt4_ & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_b_neg_, true);
            else dt_b_neg_ = delay;
        }

        // OC4D Logic (COM4D is TCCR4C bits 3:2)
        u8 com_d = (tccrc_ >> 2) & 0x03U;
        if (com_d == 2) {
            apply_pin_level(pin_d_neg_, false);
            u8 delay = static_cast<u8>(((dt4_ >> 4U) & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_d_, true);
            else dt_d_ = delay;
        } else if (com_d == 3) {
            apply_pin_level(pin_d_, false);
            u8 delay = static_cast<u8>((dt4_ & 0x0FU) << ((tccrb_ >> 4U) & 0x03U));
            if (delay == 0) apply_pin_level(pin_d_neg_, true);
            else dt_d_neg_ = delay;
        }
    }
}

} // namespace vioavr::core
