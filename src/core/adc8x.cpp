#include "vioavr/core/adc8x.hpp"
#include "vioavr/core/vref.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include "vioavr/core/logger.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace vioavr::core {

Adc8x::Adc8x(const Adc8xDescriptor& desc) noexcept : desc_(desc) {
    std::vector<u16> addrs;
    auto add_if_valid = [&](u16 addr) {
        if (addr != 0) addrs.push_back(addr);
    };

    add_if_valid(desc_.ctrla_address);
    add_if_valid(desc_.ctrlb_address);
    add_if_valid(desc_.ctrlc_address);
    add_if_valid(desc_.ctrld_address);
    add_if_valid(desc_.ctrle_address);
    add_if_valid(desc_.sampctrl_address);
    add_if_valid(desc_.muxpos_address);
    add_if_valid(desc_.muxneg_address);
    add_if_valid(desc_.command_address);
    add_if_valid(desc_.evctrl_address);
    add_if_valid(desc_.intctrl_address);
    add_if_valid(desc_.intflags_address);
    add_if_valid(desc_.dbgctrl_address);
    add_if_valid(desc_.temp_address);
    add_if_valid(desc_.res_address);
    add_if_valid(desc_.res_address + 1);
    if (desc_.is_tiny2) {
        add_if_valid(desc_.ctrlf_address);
        add_if_valid(desc_.pgactrl_address);
        if (desc_.res_address != 0) {
            add_if_valid(desc_.res_address + 2);
            add_if_valid(desc_.res_address + 3);
        }
        if (desc_.sample_address != 0) {
            add_if_valid(desc_.sample_address);
            add_if_valid(desc_.sample_address + 1);
        }
    }
    add_if_valid(desc_.winlt_address);
    add_if_valid(desc_.winlt_address + 1);
    add_if_valid(desc_.winht_address);
    add_if_valid(desc_.winht_address + 1);
    add_if_valid(desc_.status_address);
    
    // Sort and compact ranges
    std::sort(addrs.begin(), addrs.end());
    addrs.erase(std::unique(addrs.begin(), addrs.end()), addrs.end());
    
    size_t count = 0;
    if (!addrs.empty()) {
        u16 start = addrs[0];
        u16 end = addrs[0];
        for (size_t i = 1; i < addrs.size(); ++i) {
            if (addrs[i] == end + 1) {
                end = addrs[i];
            } else {
                ranges_[count++] = {start, end};
                start = addrs[i];
                end = addrs[i];
                if (count >= ranges_.size()) break;
            }
        }
        if (count < ranges_.size()) {
            ranges_[count++] = {start, end};
        }
    }
    num_ranges_ = count;
}

void Adc8x::set_event_system(EventSystem* evsys) noexcept {
    evsys_ = evsys;
    if (evsys_ && desc_.user_event_address != 0) {
        u16 user_base = evsys_->users_base();
        if (desc_.user_event_address >= user_base) {
            u8 user_index = static_cast<u8>(desc_.user_event_address - user_base);
            evsys_->register_user_callback(user_index, [this](bool) {
                const bool trig_ok = desc_.is_tiny2
                    ? ((command_ & 0x07U) == 0x04U)
                    : ((evctrl_ & 0x01U) != 0U);
                if (is_enabled() && trig_ok) {
                    start_conversion();
                }
            });
        }
    }
}

void Adc8x::reset() noexcept {
    ctrla_ = 0;
    ctrlb_ = 0;
    ctrlc_ = 0;
    ctrld_ = 0;
    ctrle_ = 0;
    sampctrl_ = 0;
    muxpos_ = 0; // ATmega4809 resets MUXPOS to 0 (AIN0)
    muxneg_ = 0;
    command_ = 0;
    evctrl_ = 0;
    intctrl_ = 0;
    intflags_ = 0;
    dbgctrl_ = 0;
    calib_ = 0;
    ctrlf_ = 0;
    pgactrl_ = 0;
    res_ = 0;
    sample_ = 0;
    result32_ = 0;
    winlt_ = 0;
    winht_ = 0;
    converting_ = false;
    state_ = AdcPhase::idle;
    fractional_cycles_ = 0;
    cycles_in_phase_ = 0;
    current_sample_ = 0;
    accumulated_res_ = 0;
    res_latch_ = 0;
    result32_latch_ = 0;
    res_latch_valid_ = false;
}

void Adc8x::tick(u64 elapsed_cycles) noexcept {
            // debug is_enabled()?1:0, (int)state_, (int)converting_);
    if (!is_enabled()) {
        state_ = AdcPhase::idle;
        converting_ = false;
        return;
    }

    if (state_ == AdcPhase::idle) {
        return;
    }

    u16 prescaler = get_prescaler();
    u64 total_cycles = elapsed_cycles + fractional_cycles_;
    u64 adc_ticks = total_cycles / prescaler;
    fractional_cycles_ = total_cycles % prescaler;

    for (u64 t = 0; t < adc_ticks; ++t) {
        if (cycles_in_phase_ > 0) {
            cycles_in_phase_--;
        }

        if (cycles_in_phase_ == 0) {
            switch (state_) {
            case AdcPhase::startup: {
                state_ = AdcPhase::sample;
                const u32 sampdly = desc_.is_tiny2 ? 0U : (ctrld_ & 0x0FU);
                cycles_in_phase_ = 2 + (desc_.is_tiny2 ? ctrle_ : (sampctrl_ & 0x1FU)) + sampdly;
                break;
            }

            case AdcPhase::sample:
                state_ = AdcPhase::convert;
                cycles_in_phase_ = 13;
                break;

            case AdcPhase::convert: {
                complete_conversion();
                current_sample_++;
                if (current_sample_ < get_sample_count()) {
                    state_ = AdcPhase::sample;
                    const u32 sampdly = desc_.is_tiny2 ? 0U : (ctrld_ & 0x0FU);
                    cycles_in_phase_ = 2 + (desc_.is_tiny2 ? ctrle_ : (sampctrl_ & 0x1FU)) + sampdly;
                } else {
                    u32 result = accumulated_res_;
                    process_sample_result(result);
                    const bool freerun = desc_.is_tiny2 ? ((ctrlf_ & 0x20U) != 0U) : ((ctrla_ & 0x02U) != 0U);
                    if (freerun) { // FREERUN — auto-restart
                        state_ = AdcPhase::sample;
                        converting_ = true;
                        current_sample_ = 0;
                        accumulated_res_ = 0;
                        const u32 sampdly = desc_.is_tiny2 ? 0U : (ctrld_ & 0x0FU);
                        cycles_in_phase_ = 2 + (desc_.is_tiny2 ? ctrle_ : (sampctrl_ & 0x1FU)) + sampdly;
                    } else {
                        state_ = AdcPhase::idle;
                        converting_ = false;
                    }
                }
                break;
            }

            default:
                break;
            }
        }
    }
}

u8 Adc8x::read(u16 address) noexcept {
    u8 val = 0;
    if (address == desc_.ctrla_address) val = ctrla_;
    else if (address == desc_.ctrlb_address) val = ctrlb_;
    else if (address == desc_.ctrlc_address) val = ctrlc_;
    else if (address == desc_.ctrld_address) val = ctrld_;
    else if (address == desc_.ctrle_address) val = ctrle_;
    else if (address == desc_.sampctrl_address) val = sampctrl_;
    else if (address == desc_.muxpos_address) val = muxpos_;
    else if (address == desc_.muxneg_address) val = muxneg_;
    else if (address == desc_.command_address) val = 0;
    else if (address == desc_.evctrl_address) val = evctrl_;
    else if (address == desc_.intctrl_address) val = intctrl_;
    else if (address == desc_.intflags_address) val = intflags_;
    else if (address == desc_.dbgctrl_address) val = dbgctrl_;
    else if (address == desc_.temp_address) val = 0;
    else if (desc_.calib_address != 0 && address == desc_.calib_address) val = calib_;
    else if (address == desc_.res_address) {
        val = static_cast<u8>(res_);
        res_latch_ = res_;
        result32_latch_ = result32_;
        res_latch_valid_ = true;
        intflags_ &= ~0x01U;
        sync_bus_data();
        update_interrupt_state();
    }
    else if (address == desc_.res_address + 1) val = static_cast<u8>((desc_.is_tiny2 ? (res_latch_valid_ ? result32_latch_ : result32_) : static_cast<u32>(res_latch_valid_ ? res_latch_ : res_)) >> 8);
    else if (desc_.is_tiny2 && address == desc_.res_address + 2) val = static_cast<u8>((res_latch_valid_ ? result32_latch_ : result32_) >> 16);
    else if (desc_.is_tiny2 && address == desc_.res_address + 3) val = static_cast<u8>((res_latch_valid_ ? result32_latch_ : result32_) >> 24);
    else if (desc_.is_tiny2 && desc_.ctrlf_address != 0 && address == desc_.ctrlf_address) val = ctrlf_;
    else if (desc_.is_tiny2 && desc_.pgactrl_address != 0 && address == desc_.pgactrl_address) val = pgactrl_;
    else if (desc_.is_tiny2 && desc_.sample_address != 0 && address == desc_.sample_address) val = static_cast<u8>(sample_);
    else if (desc_.is_tiny2 && desc_.sample_address != 0 && address == desc_.sample_address + 1) val = static_cast<u8>(sample_ >> 8);
    else if (address == desc_.winlt_address) val = static_cast<u8>(winlt_);
    else if (address == desc_.winlt_address + 1) val = static_cast<u8>(winlt_ >> 8);
    else if (address == desc_.winht_address) val = static_cast<u8>(winht_);
    else if (address == desc_.winht_address + 1) val = static_cast<u8>(winht_ >> 8);
    
    // ADCBUSY status register (device-specific, set in descriptor)
    if (desc_.status_address != 0 && address == desc_.status_address) {
       if (converting_) val |= 0x01U; // ADCBUSY
    }

    return val;
}

void Adc8x::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        ctrla_ = value;
    } else if (address == desc_.ctrlb_address) {
        ctrlb_ = value;
    } else if (address == desc_.ctrlc_address) {
        ctrlc_ = value;
    } else if (address == desc_.ctrld_address) {
        ctrld_ = value;
    } else if (address == desc_.ctrle_address) {
        ctrle_ = value;
    } else if (address == desc_.sampctrl_address) {
        sampctrl_ = value;
    } else if (address == desc_.muxpos_address) {
        muxpos_ = value;
        if (desc_.is_tiny2 && is_enabled() && (command_ & 0x07U) == 0x02U) {
            start_conversion();
        }
    } else if (address == desc_.muxneg_address) {
        muxneg_ = value;
        if (desc_.is_tiny2 && is_enabled() && (command_ & 0x07U) == 0x03U) {
            start_conversion();
        }
    } else if (desc_.is_tiny2 && desc_.ctrlf_address != 0 && address == desc_.ctrlf_address) {
        ctrlf_ = value;
    } else if (desc_.is_tiny2 && desc_.pgactrl_address != 0 && address == desc_.pgactrl_address) {
        pgactrl_ = value;
    } else if (address == desc_.command_address) {
        if (desc_.is_tiny2) {
            command_ = value;
            const u8 start_cmd = value & 0x07U;
            if (start_cmd == 0x00U) {
                state_ = AdcPhase::idle;
                converting_ = false;
            } else if (start_cmd == 0x01U) {
                start_conversion();
            }
        } else {
            if (value & 0x01U) start_conversion();
        }
    } else if (address == desc_.evctrl_address) {
        evctrl_ = value;
    } else if (address == desc_.intctrl_address) {
        intctrl_ = value;
        update_interrupt_state();
    } else if (address == desc_.intflags_address) {
        intflags_ &= ~value; // Clear on write 1
        sync_bus_data();
        update_interrupt_state();
    } else if (address == desc_.dbgctrl_address) {
        dbgctrl_ = value;
    } else if (address == desc_.winlt_address) {
        winlt_ = (winlt_ & 0xFF00U) | value;
    } else if (address == desc_.winlt_address + 1) {
        winlt_ = (winlt_ & 0x00FFU) | (static_cast<u16>(value) << 8);
    } else if (address == desc_.winht_address) {
        winht_ = (winht_ & 0xFF00U) | value;
    } else if (address == desc_.winht_address + 1) {
        winht_ = (winht_ & 0x00FFU) | (static_cast<u16>(value) << 8);
    } else if (desc_.calib_address != 0 && address == desc_.calib_address) {
        calib_ = value;
    }
}

bool Adc8x::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if ((intctrl_ & 0x01U) && (intflags_ & 0x01U)) { // RESRDY
        request.vector_index = desc_.res_ready_vector_index;
        return true;
    }
    if (desc_.is_tiny2) {
        if ((intctrl_ & 0x02U) && (intflags_ & 0x02U)) { // SAMPRDY
            request.vector_index = static_cast<u8>(desc_.res_ready_vector_index + 1U);
            return true;
        }
        if ((intctrl_ & 0x3CU) && (intflags_ & 0x3CU)) { // WCMP / RESOVR / SAMPOVR / TRIGOVR -> ERROR
            request.vector_index = desc_.wcomp_vector_index;
            return true;
        }
        return false;
    }
    if ((intctrl_ & 0x02U) && (intflags_ & 0x02U)) { // WCOMP (0/1-series)
        request.vector_index = desc_.wcomp_vector_index;
        return true;
    }
    return false;
}

bool Adc8x::consume_interrupt_request(InterruptRequest& request) noexcept {
    if (!pending_interrupt_request(request)) return false;
    // All AVR8X ADC INTFLAGS (RESRDY, SAMPRDY, WCMP/WCOMP, RESOVR, SAMPOVR, TRIGOVR)
    // are W1C or cleared by reading RESULT/SAMPLE, NOT auto-cleared on ISR entry.
    sync_bus_data();
    update_interrupt_state();
    return true;
}

bool Adc8x::is_enabled() const noexcept {
    return (ctrla_ & 0x01U);
}

u16 Adc8x::get_prescaler() const noexcept {
    if (desc_.is_tiny2) {
        static constexpr u16 kTiny2Presc[16] = {
            2U, 4U, 6U, 8U, 10U, 12U, 14U, 16U,
            20U, 24U, 28U, 32U, 40U, 48U, 56U, 64U
        };
        return kTiny2Presc[ctrlb_ & 0x0FU];
    }
    u8 p = ctrlc_ & 0x07U;
    return 2U << p; // 0->2, 1->4, ..., 7->256
}

u32 Adc8x::get_sample_count() const noexcept {
    if (desc_.is_tiny2) {
        u8 sampnum = ctrlf_ & 0x0FU;
        if (sampnum > 0x0AU) sampnum = 0x0AU; // ACC1024
        return 1U << sampnum;
    }
    u8 sampnum = ctrlb_ & 0x07U;
    return 1U << sampnum;
}

void Adc8x::start_conversion() noexcept {
    if (converting_) return;
    converting_ = true;
    state_ = AdcPhase::startup;
    static constexpr u16 kInitDly[8] = {0U, 16U, 32U, 64U, 128U, 256U, 0U, 0U};
    const u32 init_dly = desc_.is_tiny2 ? 0U : kInitDly[(ctrld_ >> 5U) & 0x07U];
    cycles_in_phase_ = 2U + init_dly; // Startup is 2 cycles + CTRLD.INITDLY
    current_sample_ = 0;
    accumulated_res_ = 0;
}

void Adc8x::complete_conversion() noexcept {
    // This is called AFTER conversion phase ticks complete
    double input_voltage = 0.0;
    const bool dx_diff = desc_.is_12bit_default && ((ctrla_ & 0x20U) != 0U); // CTRLA.CONVMODE
    if (signal_bank_) {
        const u8 pos_ch = desc_.is_tiny2 ? static_cast<u8>(muxpos_ & 0x3FU) : muxpos_;
        if (pos_ch < AnalogSignalBank::kChannelCount) {
            input_voltage = signal_bank_->voltage(pos_ch);
        }
        if ((desc_.is_tiny2 && (command_ & 0x80U)) || dx_diff) {
            const u8 neg_ch = static_cast<u8>(muxneg_ & 0x3FU);
            if (neg_ch < AnalogSignalBank::kChannelCount) {
                input_voltage -= signal_bank_->voltage(neg_ch);
            }
        }
    }

    // Reference Voltage logic
    double vref = vdd_; // Default VDD
    if (desc_.is_tiny2) {
        const u8 vrefsel = ctrlc_ & 0x07U;
        switch (vrefsel) {
        case 0x00U: vref = vdd_; break;   // VDD
        case 0x02U: vref = vdd_; break;   // VREFA (fallback to vdd_ without external ref pin)
        case 0x04U: vref = 1.024; break;  // 1.024 V
        case 0x05U: vref = 2.048; break;  // 2.048 V
        case 0x06U: vref = 2.5; break;    // 2.5 V
        case 0x07U: vref = 4.096; break;  // 4.096 V
        default:    vref = vdd_; break;
        }
    } else if (desc_.is_12bit_default) {
        // AVR-Dx/Ex: ADC0.CTRLC holds TIMEBASE (not REFSEL); reference comes from VREF.ADC0REF
        vref = vref_periph_ ? vref_periph_->adc0_reference_voltage(vdd_) : vdd_;
    } else {
        u8 vrefsel = (ctrlc_ & 0x30U) >> 4U;
        if (vrefsel == 0x01U) {
            vref = vdd_; // VDD
        } else if (vref_periph_) {
            vref = vref_periph_->adc0_reference_voltage(vdd_);
        } else if (vrefsel == 0x02U) {
            vref = 2.5;
        } else {
            vref = 1.1;
        }
    }
    if (!std::isfinite(vref) || vref <= 0.0) {
        vref = (std::isfinite(vdd_) && vdd_ > 0.0) ? vdd_ : 5.0;
    }
    if (!std::isfinite(input_voltage)) {
        input_voltage = 0.0;
    }

    u32 raw_result = 0;
    if (desc_.is_tiny2) {
        double gain = 1.0;
        if (pgactrl_ & 0x01U) {
            u8 gsel = (pgactrl_ >> 5) & 0x07U;
            if (gsel > 4U) gsel = 4U;
            gain = static_cast<double>(1U << gsel); // 1X, 2X, 4X, 8X, 16X
        }
        const u8 mode = (command_ >> 4) & 0x07U;
        const bool is_diff = (command_ & 0x80U) != 0U;
        if (is_diff) {
            const double scaled = std::clamp((input_voltage * gain) / vref, -1.0, 1.0) * 2048.0;
            int32_t sval = static_cast<int32_t>(scaled);
            sval = std::clamp(sval, -2048, 2047);
            if (mode == 0U) sval >>= 4; // SINGLE_8BIT signed [-128, 127]
            sample_ = static_cast<u16>(static_cast<int16_t>(sval));
            raw_result = static_cast<u32>(sval);
        } else {
            double scaled = std::clamp((input_voltage * gain) / vref, 0.0, 1.0) * 4096.0;
            raw_result = static_cast<u32>(scaled);
            if (raw_result > 4095U) raw_result = 4095U;
            if (mode == 0U) raw_result >>= 4U; // SINGLE_8BIT
            sample_ = static_cast<u16>(raw_result);
        }
        intflags_ |= 0x02U; // SAMPRDY
        sync_bus_data();
        update_interrupt_state();
    } else if (desc_.is_12bit_default) {
        if (dx_diff) {
            const double ratio = std::clamp(input_voltage / vref, -1.0, 1.0);
            int32_t sval = static_cast<int32_t>(ratio * 2048.0);
            sval = std::clamp(sval, -2048, 2047);
            if ((ctrla_ & 0x0CU) == 0x04U) sval >>= 2; // RESSEL_10BIT_gc
            raw_result = static_cast<u32>(static_cast<u16>(static_cast<int16_t>(sval)));
        } else {
            const double ratio = std::clamp(input_voltage / vref, 0.0, 1.0);
            raw_result = static_cast<u32>(ratio * 4096.0);
            if (raw_result > 4095U) raw_result = 4095U;
            if ((ctrla_ & 0x0CU) == 0x04U) raw_result >>= 2U; // RESSEL_10BIT_gc
        }
    } else {
        const double ratio = std::clamp(input_voltage / vref, 0.0, 1.0);
        raw_result = static_cast<u32>(ratio * 1024.0);
        if (raw_result > 1023U) raw_result = 1023U;
        if (ctrla_ & 0x04U) raw_result >>= 2U;
    }

    accumulated_res_ += raw_result;
    // debug trace removed
}

void Adc8x::process_sample_result(u32 raw_accumulated) noexcept {
    // Right-shift by SAMPNUM to undo hardware oversampling
    u16 result = 0;
    if (desc_.is_tiny2) {
        result32_ = raw_accumulated;
        result = static_cast<u16>(raw_accumulated & 0xFFFFU);
    } else {
        // 0/1-series hardware stores the raw accumulated sum in ADCn.RES (no right-shift).
        result = static_cast<u16>(raw_accumulated & 0xFFFFU);
    }
    res_ = result;
    res_latch_valid_ = false;
    intflags_ |= 0x01U; // RESRDY
    // debug trace removed
    
    // Window Comparator Logic
    if (desc_.is_tiny2) {
        const u8 wmode = ctrld_ & 0x07U;
        const bool use_sample = (ctrld_ & 0x08U) != 0U; // WINSRC: 0=RESULT, 1=SAMPLE
        const bool is_diff = (command_ & 0x80U) != 0U;
        bool wcomp = false;
        if (is_diff) {
            const int32_t cmp_val = use_sample
                ? static_cast<int32_t>(static_cast<int16_t>(sample_))
                : static_cast<int32_t>(result32_);
            const int32_t lt = static_cast<int32_t>(static_cast<int16_t>(winlt_));
            const int32_t ht = static_cast<int32_t>(static_cast<int16_t>(winht_));
            if (wmode == 0x01U) wcomp = (cmp_val < lt); // BELOW
            else if (wmode == 0x02U) wcomp = (cmp_val > ht); // ABOVE
            else if (wmode == 0x03U) wcomp = (cmp_val >= lt && cmp_val <= ht); // INSIDE
            else if (wmode == 0x04U) wcomp = (cmp_val < lt || cmp_val > ht); // OUTSIDE
        } else {
            const u32 cmp_val = use_sample ? static_cast<u32>(sample_) : result32_;
            if (wmode == 0x01U) wcomp = (cmp_val < winlt_); // BELOW
            else if (wmode == 0x02U) wcomp = (cmp_val > winht_); // ABOVE
            else if (wmode == 0x03U) wcomp = (cmp_val >= winlt_ && cmp_val <= winht_); // INSIDE
            else if (wmode == 0x04U) wcomp = (cmp_val < winlt_ || cmp_val > winht_); // OUTSIDE
        }
        if (wcomp) {
            intflags_ |= 0x04U; // WCMP (bit 2 on tinyAVR 2-series)
        }
    } else {
        // Window Comparator Logic (WINCM in CTRLE on 0/1-series)
        u8 wmode = ctrle_ & 0x07U;
        const bool dx_diff = desc_.is_12bit_default && ((ctrla_ & 0x20U) != 0U);
        bool wcomp = false;
        if (dx_diff) {
            const int16_t cmp_val = static_cast<int16_t>(result);
            const int16_t lt = static_cast<int16_t>(winlt_);
            const int16_t ht = static_cast<int16_t>(winht_);
            if (wmode == 0x01U) wcomp = (cmp_val < lt); // BELOW
            else if (wmode == 0x02U) wcomp = (cmp_val > ht); // ABOVE
            else if (wmode == 0x03U) wcomp = (cmp_val >= lt && cmp_val <= ht); // INSIDE
            else if (wmode == 0x04U) wcomp = (cmp_val < lt || cmp_val > ht); // OUTSIDE
        } else {
            if (wmode == 0x01U) wcomp = (result < winlt_); // BELOW
            else if (wmode == 0x02U) wcomp = (result > winht_); // ABOVE
            else if (wmode == 0x03U) wcomp = (result >= winlt_ && result <= winht_); // INSIDE
            else if (wmode == 0x04U) wcomp = (result < winlt_ || result > winht_); // OUTSIDE
        }
        if (wcomp) {
            intflags_ |= 0x02U; // WCOMP
        }
    }

    if (evsys_ && desc_.resrd_generator_id != 0) {
        evsys_->trigger_event(desc_.resrd_generator_id);
    }

    sync_bus_data();
    update_interrupt_state();
}

// Direct bus writes intentionally bypass peripheral routing.
// INTFLAGS and RES are ADC-internal mirror state: no other peripheral
// observes them, so routing would add overhead with no benefit.
// If a future peripheral needs to snoop these writes, switch to bus_->write_data().
void Adc8x::sync_bus_data() noexcept {
    if (bus_ == nullptr) return;
    auto sp = bus_->data_space();
    if (desc_.intflags_address != 0) {
        sp[desc_.intflags_address] = intflags_;
    }
    if (desc_.res_address != 0) {
        sp[desc_.res_address] = static_cast<u8>(res_ & 0xFF);
        sp[desc_.res_address + 1] = static_cast<u8>((res_ >> 8) & 0xFF);
    }
}

void Adc8x::update_interrupt_state() noexcept {
    InterruptRequest req;
    set_interrupt_pending(pending_interrupt_request(req));
}

} // namespace vioavr::core
