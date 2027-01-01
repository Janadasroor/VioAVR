#include "vioavr/core/psc.hpp"
#include "vioavr/core/adc.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/logger.hpp"
#include <algorithm>

namespace vioavr::core {

Psc::Psc(std::string_view name, const PscDescriptor& desc, PinMux* pin_mux)
    : name_(name), desc_(desc), pin_mux_(pin_mux)
{
    std::vector<u16> addrs = {
        desc.pctl_address, desc.psoc_address, desc.pconf_address,
        desc.pim_address, desc.pifr_address, desc.picr_address,
        static_cast<u16>(desc.picr_address + 1U),
        desc.ocrsa_address, static_cast<u16>(desc.ocrsa_address + 1),
        desc.ocrra_address, static_cast<u16>(desc.ocrra_address + 1),
        desc.ocrsb_address, static_cast<u16>(desc.ocrsb_address + 1),
        desc.ocrrb_address, static_cast<u16>(desc.ocrrb_address + 1),
        desc.pfrc0a_address, desc.pfrc0b_address,
        desc.pom_address,
        desc.pcnt_address, static_cast<u16>(desc.pcnt_address + 1)
    };
    
    fault_a_.level = true;
    fault_b_.level = true;
    fault_a_.blanking_duration = desc_.blanking_duration;
    fault_b_.blanking_duration = desc_.blanking_duration;

    std::sort(addrs.begin(), addrs.end());
    for (u16 addr : addrs) {
        if (addr == 0) continue;
        if (!ranges_.empty() && addr == ranges_.back().end + 1) {
            ranges_.back().end = addr;
        } else {
            ranges_.push_back({addr, addr});
        }
    }
}

std::span<const AddressRange> Psc::mapped_ranges() const noexcept {
    return {ranges_.data(), ranges_.size()};
}

void Psc::reset() noexcept {
    counter_ = 0;
    pctl_ = 0;
    psoc_ = 0;
    pconf_ = 0;
    pim_ = 0;
    pifr_ = 0;
    picr_ = 0;
    pom_ = 0;
    ocrsa_ = 0;
    ocrra_ = 0;
    ocrsb_ = 0;
    ocrrb_ = 0;
    ocrsa_buf_ = 0;
    ocrra_buf_ = 0;
    ocrsb_buf_ = 0;
    ocrrb_buf_ = 0;
    ocr_buf_dirty_ = false;
    pfrc0a_ = 0;
    pfrc0b_ = 0;
    temp_high_ = 0;
    read_temp_high_ = 0;
    ramp_number_ = 0;
    cycle_accumulator_ = 0;
    down_counting_ = false;
    fault_active_ = false;
    last_fault_level_ = false;
    last_fault_level_b_ = false;
    fault_pending_restart_ = false;
    fault_a_.level = true;
    fault_b_.level = true;
    fault_a_.filtered_level = false;
    fault_b_.filtered_level = false;
    fault_a_.filter_samples = 0;
    fault_b_.filter_samples = 0;
    fault_a_.blanking_counter = 0;
    fault_b_.blanking_counter = 0;
    last_pulse_a_ = false;
    last_pulse_b_ = false;
    output_a_ = false;
    output_b_ = false;
    output_c_ = false;
    output_d_ = false;
    
    update_outputs();
}

u8 Psc::read(u16 address) noexcept {
    if (address == desc_.pctl_address) return pctl_;
    if (address == desc_.psoc_address) return psoc_;
    if (address == desc_.pconf_address) return pconf_;
    if (address == desc_.pim_address) return pim_;
    if (address == desc_.pifr_address) return pifr_;
    if (address == desc_.pfrc0a_address) return pfrc0a_;
    if (address == desc_.pfrc0b_address) return pfrc0b_;
    if (address == desc_.picr_address) {
        read_temp_high_ = (picr_ >> 8) & 0xFFU;
        return picr_ & 0xFFU;
    }
    if (desc_.picr_address != 0 && address == desc_.picr_address + 1) {
        return read_temp_high_;
    }
    if (address == desc_.pom_address) return pom_;
    
    if (address == desc_.ocrsa_address) {
        read_temp_high_ = (ocrsa_buf_ >> 8) & 0x0F;
        return ocrsa_buf_ & 0xFF;
    }
    if (address == desc_.ocrsa_address + 1) {
        return read_temp_high_;
    }
    
    if (address == desc_.ocrra_address) {
        read_temp_high_ = (ocrra_buf_ >> 8) & 0x0F;
        return ocrra_buf_ & 0xFF;
    }
    if (address == desc_.ocrra_address + 1) return read_temp_high_;
    
    if (address == desc_.ocrsb_address) {
        read_temp_high_ = (ocrsb_buf_ >> 8) & 0x0F;
        return ocrsb_buf_ & 0xFF;
    }
    if (address == desc_.ocrsb_address + 1) return read_temp_high_;
    
    if (address == desc_.ocrrb_address) {
        read_temp_high_ = (ocrrb_buf_ >> 8) & 0x0F;
        return ocrrb_buf_ & 0xFF;
    }
    if (address == desc_.ocrrb_address + 1) return read_temp_high_;
    
    if (address == desc_.pcnt_address) return counter_ & 0xFF;
    if (desc_.pcnt_address != 0 && address == desc_.pcnt_address + 1) return (counter_ >> 8) & 0x0F;
    
    return 0;
}

void Psc::write(u16 address, u8 value) noexcept {
    if (address == desc_.pctl_address) {
        bool run = (value & desc_.prun_mask);
        if (run && !(pctl_ & desc_.prun_mask)) {
            counter_ = 0;
            down_counting_ = false;
            fault_active_ = false;
            if ((pconf_ & 0x20U) == 0U) {
                ocrsa_ = ocrsa_buf_;
                ocrra_ = ocrra_buf_;
                ocrsb_ = ocrsb_buf_;
                ocrrb_ = ocrrb_buf_;
                ocr_buf_dirty_ = false;
            }
        } else if (!run) {
            fault_active_ = false;
        }
        pctl_ = value;
    } else if (address == desc_.psoc_address) {
        psoc_ = value;
    } else if (address == desc_.pconf_address) {
        pconf_ = value;
    } else if (address == desc_.pim_address) {
        pim_ = value;
    } else if (address == desc_.pifr_address) {
        pifr_ &= static_cast<u8>(~(value & ~0x06U)); // preserve read-only PRN bits [2:1]
    } else if (address == desc_.pfrc0a_address) {
        pfrc0a_ = value;
    } else if (address == desc_.pfrc0b_address) {
        pfrc0b_ = value;
    } else if (address == desc_.picr_address) {
        temp_high_ = value;
    } else if (desc_.picr_address != 0 && address == desc_.picr_address + 1) {
        picr_ = (static_cast<u16>(value) << 8U) | temp_high_;
    } else if (address == desc_.pom_address) {
        pom_ = value;
    } else if (address >= desc_.ocrsa_address && address < desc_.ocrsa_address + 8) {
        u8 offset = address - desc_.ocrsa_address;
        if (offset % 2 == 1) {
            // High byte written first (High is at odd offset)
            temp_high_ = value;
        } else {
            // Low byte written second, completing the 16-bit value
            u16 val = (u16(temp_high_) << 8) | value;
            const bool running = (pctl_ & desc_.prun_mask) != 0U;
            if (offset == 0) { ocrsa_buf_ = val; if (!running) ocrsa_ = val; read_temp_high_ = temp_high_; }
            else if (offset == 2) { ocrra_buf_ = val; if (!running) ocrra_ = val; read_temp_high_ = temp_high_; }
            else if (offset == 4) { ocrsb_buf_ = val; if (!running) ocrsb_ = val; read_temp_high_ = temp_high_; }
            else if (offset == 6) { ocrrb_buf_ = val; if (!running) ocrrb_ = val; read_temp_high_ = temp_high_; }
            if (running) {
                ocr_buf_dirty_ = true;
            }
        }
    }
    update_outputs();
}

void Psc::tick(u64 elapsed_cycles) noexcept {
    if (!(pctl_ & desc_.prun_mask)) {
        cycle_accumulator_ = 0;
        update_outputs();
        return;
    }

    // High-Resolution clocking (PLL 64MHz vs I/O 16MHz)
    u64 effective_cycles = elapsed_cycles;
    if (pconf_ & desc_.clksel_mask) {
        bool pll_locked = true;
        if (bus_ && desc_.pllcsr_address != 0) {
            u8 pllcsr = bus_->read_data(desc_.pllcsr_address);
            pll_locked = (pllcsr & 0x01); // PLOCK
        }
        if (pll_locked) {
            effective_cycles *= 4;
        }
    }

    u8 ppre = (pctl_ & desc_.ppre_mask) >> 6;
    u32 divisor = 1;
    if (ppre == 1) divisor = 4;
    else if (ppre == 2) divisor = 32;
    else if (ppre == 3) divisor = 256;

    cycle_accumulator_ += effective_cycles;
    if (cycle_accumulator_ < divisor) return;

    u64 ticks = cycle_accumulator_ / divisor;
    cycle_accumulator_ %= divisor;

    u8 mode_val = (pconf_ & desc_.mode_mask) >> 3; 
    // PMODE: 0=One-Ramp, 1=Two-Ramp, 2=Four-Ramp, 3=Centered
    bool is_two_ramp = (mode_val == 1);
    bool is_four_ramp = (mode_val == 2);
    bool is_centered = (mode_val == 3);

    for (u64 i = 0; i < ticks; ++i) {
        // 1. Process Fault/Filter Logic for Channel A
        bool trigger_level_a = (pfrc0a_ & 0x20); // PELEV
        bool raw_triggered_a = (fault_a_.level == trigger_level_a);
        
        // Blanking Logic A
        if (fault_a_.blanking_counter > 0) {
            raw_triggered_a = false; 
            fault_a_.blanking_counter--;
        }

        if (pfrc0a_ & 0x10) { // PFLTE (Filter Enable)
            if (raw_triggered_a != fault_a_.filtered_level) {
                fault_a_.filter_samples++;
                if (fault_a_.filter_samples >= 4) {
                    fault_a_.filtered_level = raw_triggered_a;
                }
            } else {
                fault_a_.filter_samples = 0;
            }
        } else {
            fault_a_.filtered_level = raw_triggered_a;
        }

        // 2. Process Fault/Filter Logic for Channel B
        bool trigger_level_b = (pfrc0b_ & 0x20); // PELEV
        bool raw_triggered_b = (fault_b_.level == trigger_level_b);
        
        // Blanking Logic B
        if (fault_b_.blanking_counter > 0) {
            raw_triggered_b = false;
            fault_b_.blanking_counter--;
        }

        if (pfrc0b_ & 0x10) { // PFLTE (Filter Enable)
            if (raw_triggered_b != fault_b_.filtered_level) {
                fault_b_.filter_samples++;
                if (fault_b_.filter_samples >= 4) {
                    fault_b_.filtered_level = raw_triggered_b;
                }
            } else {
                fault_b_.filter_samples = 0;
            }
        } else {
            fault_b_.filtered_level = raw_triggered_b;
        }

        // 3. Handle PRFM (Retrigger and Fault Mode) for both channels A and B
        u8 prfm_a = (pfrc0a_ & 0x0F);
        u8 prfm_b = (pfrc0b_ & 0x0F);
        bool fault_occured = false;

        auto eval_prfm = [&](u8 prfm, bool filtered, bool last_level) {
            if (!filtered) return;
            switch (prfm) {
                case 0x01: // Retrigger on Edge
                    if (!last_level) { counter_ = 0; down_counting_ = false; }
                    break;
                case 0x02: // Retrigger on Level
                    counter_ = 0; down_counting_ = false;
                    break;
                case 0x04: // Cycle-by-Cycle
                case 0x06: // Fault on Level (Auto Restart)
                case 0x07: // Fault on Level (No Auto Restart)
                    fault_occured = true;
                    break;
                case 0x05: // Reserved (no action)
                default: break;
            }
        };

        eval_prfm(prfm_a, fault_a_.filtered_level, last_fault_level_);
        eval_prfm(prfm_b, fault_b_.filtered_level, last_fault_level_b_);

        if (fault_occured && !fault_active_) {
            fault_active_ = true;
            pifr_ |= desc_.capt_flag_mask; // Fault interrupt
            if (bus_) bus_->request_analysis_freeze();
            update_outputs();
        } else if (!fault_occured && fault_active_) {
            if (prfm_a == 0x06 || prfm_b == 0x06) { // Auto-restart mode
                fault_active_ = false;
            }
        }

        last_fault_level_ = fault_a_.filtered_level;
        last_fault_level_b_ = fault_b_.filtered_level;

        // 4. Counter Logic
        if (fault_active_) {
            if (prfm_a == 0x07 || prfm_b == 0x07) continue; // In mode 7, counter stops
        }

        auto handle_end_of_cycle = [&]() {
            pifr_ |= desc_.ec_flag_mask;
            latch_buffered_ocr();
            notify_adc();
            if (prfm_a == 0x04 || prfm_b == 0x04) {
                fault_active_ = false;
            }
        };

        if (down_counting_) {
            if (counter_ > 0) counter_--;
            else {
                down_counting_ = false;
                handle_end_of_cycle();
            }
        } else {
            counter_++;
            u16 top = ocrrb_;
            if (is_four_ramp) {
                if (ramp_number_ == 0) top = ocrsa_;
                else if (ramp_number_ == 1) top = ocrra_;
                else if (ramp_number_ == 2) top = ocrsb_;
            }
            
            if (counter_ >= top) {
                if (is_four_ramp) {
                    counter_ = 0;
                    ramp_number_ = (ramp_number_ + 1) % 4;
                    // Update PRN bits in PIFR (bits 1-2)
                    pifr_ = (pifr_ & ~0x06) | (ramp_number_ << 1);
                    if (ramp_number_ == 0) {
                        handle_end_of_cycle();
                    }
                } else if (is_two_ramp || is_centered) {
                    down_counting_ = true;
                } else {
                    counter_ = 0;
                    handle_end_of_cycle();
                    
                    if (pctl_ & desc_.pccyc_mask) {
                        pctl_ &= ~desc_.prun_mask;
                        update_outputs();
                        break;
                    }
                }
            }
        }
        update_outputs();
    }
}

void Psc::latch_buffered_ocr() noexcept {
    // AT90PWM316 PCNFn bit 5 = PLOCKn: hold buffered OCR updates until cleared
    if (ocr_buf_dirty_ && (pconf_ & 0x20U) == 0U) {
        ocrsa_ = ocrsa_buf_;
        ocrra_ = ocrra_buf_;
        ocrsb_ = ocrsb_buf_;
        ocrrb_ = ocrrb_buf_;
        ocr_buf_dirty_ = false;
    }
}

void Psc::notify_adc() noexcept {
    if (adc_trigger_) {
        AdcAutoTriggerSource src = AdcAutoTriggerSource::psc0_sync;
        if (desc_.psc_index == 1) src = AdcAutoTriggerSource::psc1_sync;
        else if (desc_.psc_index == 2) src = AdcAutoTriggerSource::psc2_sync;
        adc_trigger_->notify_auto_trigger(src);
    }
}

void Psc::notify_fault(bool level, u8 channel) noexcept {
    if (channel == 0) {
        fault_a_.level = level;
        if (!(pfrc0a_ & 0x10)) { // PFLTE (asynchronous)
            bool trigger_level_a = (pfrc0a_ & 0x20); // PELEV
            fault_a_.filtered_level = (fault_a_.level == trigger_level_a);
            
            u8 prfm_a = (pfrc0a_ & 0x0F);
            if (fault_a_.filtered_level) {
                if (prfm_a == 0x04 || prfm_a == 0x06 || prfm_a == 0x07) {
                    if (!fault_active_) {
                        fault_active_ = true;
                        pifr_ |= desc_.capt_flag_mask;
                        if (bus_) bus_->request_analysis_freeze();
                    }
                } else if (prfm_a == 0x01) {
                    if (!last_fault_level_) {
                        counter_ = 0;
                        down_counting_ = false;
                    }
                } else if (prfm_a == 0x02) {
                    counter_ = 0;
                    down_counting_ = false;
                }
            } else {
                if (fault_active_) {
                    if (prfm_a == 0x06) {
                        fault_active_ = false;
                    }
                }
            }
            last_fault_level_ = fault_a_.filtered_level;
            update_outputs();
        }
    } else if (channel == 1) {
        fault_b_.level = level;
        if (!(pfrc0b_ & 0x10)) {
            bool trigger_level_b = (pfrc0b_ & 0x20);
            fault_b_.filtered_level = (fault_b_.level == trigger_level_b);

            u8 prfm_b = (pfrc0b_ & 0x0F);
            if (fault_b_.filtered_level) {
                if (prfm_b == 0x04 || prfm_b == 0x06 || prfm_b == 0x07) {
                    if (!fault_active_) {
                        fault_active_ = true;
                        pifr_ |= desc_.capt_flag_mask;
                        if (bus_) bus_->request_analysis_freeze();
                    }
                } else if (prfm_b == 0x01) {
                    if (!last_fault_level_b_) {
                        counter_ = 0;
                        down_counting_ = false;
                    }
                } else if (prfm_b == 0x02) {
                    counter_ = 0;
                    down_counting_ = false;
                }
            } else {
                if (fault_active_ && prfm_b == 0x06) {
                    fault_active_ = false;
                }
            }
            last_fault_level_b_ = fault_b_.filtered_level;
            update_outputs();
        }
    }
}

void Psc::update_outputs() noexcept {

    if (!(pctl_ & desc_.prun_mask)) {
        output_a_ = output_b_ = output_c_ = output_d_ = false;
    } else {
        bool pulse_a = false;
        bool pulse_b = false;
        if (pctl_ & desc_.pbfm_mask) {
            u8 mode_val = (pconf_ & desc_.mode_mask) >> 3;
            // BFM vs PBFM selection:
            // - Centered mode (mode bits=11, mode_val==3) -> PBFM
            // - Two-ramp mode (mode bits=01, mode_val==1) -> BFM
            // - Other modes: fall back to OCRSB heuristic (OCRSB>0 = BFM)
            bool is_pbfm = (mode_val == 3) || (mode_val != 1 && ocrsb_ == 0);
            if (!is_pbfm) {
                // Burst Flank Modulation (BFM):
                // Pulse 1 is defined by OCRnSA and OCRnRA
                // Pulse 2 is defined by OCRnSB and OCRnRB
                bool in_pulse1 = (counter_ >= ocrsa_ && counter_ < ocrra_);
                bool in_pulse2 = (counter_ >= ocrsb_ && counter_ < ocrrb_);
                pulse_a = in_pulse1 || in_pulse2;
                pulse_b = pulse_a;
            } else {
                // Phase Balanced Flank Modulation (PBFM):
                // The pulse defined by OCRnSA and OCRnRA is centered around the middle of the cycle (ocrrb_ / 2).
                u16 top = ocrrb_;
                u16 width_a = (ocrra_ > ocrsa_) ? (ocrra_ - ocrsa_) : 0;
                u16 center = top / 2;
                u16 start_a = (width_a < top && (width_a / 2) <= center) ? (center - width_a / 2) : 0;
                u16 end_a = start_a + width_a;
                pulse_a = (counter_ >= start_a && counter_ < end_a);
                
                // Similarly for pulse_b:
                u16 width_b = (ocrrb_ > ocrsb_) ? (ocrrb_ - ocrsb_) : 0;
                u16 start_b = (width_b < top && (width_b / 2) <= center) ? (center - width_b / 2) : 0;
                u16 end_b = start_b + width_b;
                pulse_b = (counter_ >= start_b && counter_ < end_b);
            }
        } else if (((pconf_ & desc_.mode_mask) >> 3) == 2U) {
            // Four-ramp mode: ramp 0=[0..OCRSA), ramp 1=[0..OCRRA), ramp 2=[0..OCRSB), ramp 3=[0..OCRRB)
            pulse_a = (ramp_number_ == 1U);
            pulse_b = (ramp_number_ == 3U);
        } else {
            if (ocrsa_ > ocrra_) {
                pulse_a = (counter_ >= ocrsa_ || counter_ < ocrra_);
            } else {
                pulse_a = (counter_ >= ocrsa_ && counter_ < ocrra_);
            }

            if (ocrsb_ < ocrsa_ && ocrsb_ < ocrra_ && ocrra_ <= ocrrb_) {
                // Phase-shifted One-Ramp wrap-around: OUTB occupies
                // [0, OCRnSB) U [OCRnRA + DT, OCRnRB) where DT = OCRnSA - OCRnSB.
                u16 dt = ocrsa_ - ocrsb_;
                u32 end_dt = static_cast<u32>(ocrra_) + static_cast<u32>(dt);
                pulse_b = (counter_ < ocrsb_) ||
                          (end_dt < ocrrb_ && counter_ >= static_cast<u16>(end_dt) && counter_ < ocrrb_);
            } else if (ocrsb_ > ocrrb_) {
                pulse_b = (counter_ >= ocrsb_ || counter_ < ocrrb_);
            } else {
                pulse_b = (counter_ >= ocrsb_ && counter_ < ocrrb_);
            }
        }
        
        bool pop = (pconf_ & 0x04) != 0;
        bool paoc_a = (pctl_ & desc_.paoca_mask);
        bool paoc_b = (pctl_ & desc_.paocb_mask);

        if (fault_active_) {
            output_a_ = paoc_a ? (pulse_a ^ pop) : pop;
            output_b_ = paoc_b ? (pulse_b ^ pop) : pop;
            
            if (desc_.psc_index == 2) {
                output_c_ = paoc_a ? (pulse_a ^ pop) : pop;
                output_d_ = paoc_b ? (pulse_b ^ pop) : pop;
            }
        } else {
            bool en_a = (psoc_ & desc_.poena_mask);
            output_a_ = en_a && (pulse_a ^ pop);
            bool en_b = (psoc_ & desc_.poenb_mask);
            output_b_ = en_b && (pulse_b ^ pop);

            if (desc_.psc_index == 2) {
                bool en_c = (psoc_ & desc_.poenc_mask);
                bool en_d = (psoc_ & desc_.poend_mask);
                output_c_ = en_c && (pulse_a ^ pop);
                output_d_ = en_d && (pulse_b ^ pop);
            }
        }

        // Trigger Blanking on switching events
        if (pulse_a != last_pulse_a_) {
            if (fault_a_.blanking_duration > 0) {
                fault_a_.blanking_counter = fault_a_.blanking_duration;
            }
            last_pulse_a_ = pulse_a;
        }
        if (pulse_b != last_pulse_b_) {
            if (fault_b_.blanking_duration > 0) {
                fault_b_.blanking_counter = fault_b_.blanking_duration;
            }
            last_pulse_b_ = pulse_b;
        }
    }

    // Apply POM Output Matrix routing for PSC2.
    // POM2 register (0xF1): POMV2A (bits 3:0) selects which ramp drives OutA/OutB,
    // POMV2B (bits 7:4) selects which ramp drives OutC/OutD.
    // POME2 (bit 0 of PCNF2) must be set to enable the output matrix.
    bool phys_a = output_a_, phys_b = output_b_;
    bool phys_c = output_c_, phys_d = output_d_;
    if (desc_.psc_index == 2 && (pconf_ & 0x01)) {
        // AT90PWM216/316 POM2: POMV2A (bits 3:0) selects ramp signals for OutA/OutB;
        // POMV2B (bits 7:4) selects ramp signals for OutC/OutD.
        const u8 pom_a = pom_ & 0x0FU;
        const u8 pom_b = static_cast<u8>((pom_ >> 4U) & 0x0FU);
        if (pom_a != 0U) {
            if (fault_active_) {
                phys_a = false;
                phys_b = false;
            } else {
                const bool a_mix = ((pom_a & 0x01U) && output_a_) ||
                                   ((pom_a & 0x02U) && output_b_) ||
                                   ((pom_a & 0x04U) && output_c_) ||
                                   ((pom_a & 0x08U) && output_d_);
                phys_a = a_mix;
                phys_b = !a_mix;
            }
        }
        if (pom_b != 0U) {
            if (fault_active_) {
                phys_c = false;
                phys_d = false;
            } else {
                const bool c_mix = ((pom_b & 0x01U) && output_a_) ||
                                   ((pom_b & 0x02U) && output_b_) ||
                                   ((pom_b & 0x04U) && output_c_) ||
                                   ((pom_b & 0x08U) && output_d_);
                phys_c = c_mix;
                phys_d = !c_mix;
            }
        }
    }

    // Update physical pins only if enabled in PSOC
    if (pin_mux_ && desc_.outa_pin_address) {
        if (psoc_ & 0x01) {
            pin_mux_->claim_pin_by_address(desc_.outa_pin_address, desc_.outa_pin_bit, PinOwner::psc);
            pin_mux_->update_pin_by_address(desc_.outa_pin_address, desc_.outa_pin_bit, PinOwner::psc, true, phys_a);
        } else {
            pin_mux_->release_pin_by_address(desc_.outa_pin_address, desc_.outa_pin_bit, PinOwner::psc);
        }
    }
    if (pin_mux_ && desc_.outb_pin_address) {
        if (psoc_ & 0x04) {
            pin_mux_->claim_pin_by_address(desc_.outb_pin_address, desc_.outb_pin_bit, PinOwner::psc);
            pin_mux_->update_pin_by_address(desc_.outb_pin_address, desc_.outb_pin_bit, PinOwner::psc, true, phys_b);
        } else {
            pin_mux_->release_pin_by_address(desc_.outb_pin_address, desc_.outb_pin_bit, PinOwner::psc);
        }
    }
    if (pin_mux_ && desc_.outc_pin_address) {
        if (psoc_ & 0x02) {
            pin_mux_->claim_pin_by_address(desc_.outc_pin_address, desc_.outc_pin_bit, PinOwner::psc);
            pin_mux_->update_pin_by_address(desc_.outc_pin_address, desc_.outc_pin_bit, PinOwner::psc, true, phys_c); 
        } else {
            pin_mux_->release_pin_by_address(desc_.outc_pin_address, desc_.outc_pin_bit, PinOwner::psc);
        }
    }
    if (pin_mux_ && desc_.outd_pin_address) {
        if (psoc_ & 0x08) {
            pin_mux_->claim_pin_by_address(desc_.outd_pin_address, desc_.outd_pin_bit, PinOwner::psc);
            pin_mux_->update_pin_by_address(desc_.outd_pin_address, desc_.outd_pin_bit, PinOwner::psc, true, phys_d);
        } else {
            pin_mux_->release_pin_by_address(desc_.outd_pin_address, desc_.outd_pin_bit, PinOwner::psc);
        }
    }
}

bool Psc::pending_interrupt_request(InterruptRequest& req) const noexcept {
    if ((pifr_ & desc_.ec_flag_mask) && (pim_ & desc_.ec_flag_mask)) {
        req.vector_index = desc_.ec_vector_index;
        return true;
    }
    if ((pifr_ & desc_.capt_flag_mask) && (pim_ & desc_.capt_flag_mask)) {
        req.vector_index = desc_.capt_vector_index;
        return true;
    }
    return false;
}

bool Psc::consume_interrupt_request(InterruptRequest& req) noexcept {
    if ((pifr_ & desc_.ec_flag_mask) && (pim_ & desc_.ec_flag_mask)) {
        req.vector_index = desc_.ec_vector_index;
        pifr_ &= ~desc_.ec_flag_mask;
        return true;
    }
    if ((pifr_ & desc_.capt_flag_mask) && (pim_ & desc_.capt_flag_mask)) {
        req.vector_index = desc_.capt_vector_index;
        pifr_ &= ~desc_.capt_flag_mask;
        return true;
    }
    return false;
}

} // namespace vioavr::core
