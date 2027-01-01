#include "vioavr/core/adc.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/analog_comparator.hpp"
#include "vioavr/core/ext_interrupt.hpp"
#include "vioavr/core/timer8.hpp"
#include "vioavr/core/logger.hpp"

#include <algorithm>
#include <cmath>
#include <vector>
#include <bit>

namespace vioavr::core {
    
static void adc_callback(u64 cycle, void* param) {
    static_cast<Adc*>(param)->on_event(cycle);
}

Adc::Adc(std::string_view name,
         const AdcDescriptor& descriptor,
         PinMux& pin_mux,
         u8 source_id,
         u16 conversion_cycles) noexcept
    : name_(name),
      desc_(descriptor),
      pin_mux_(&pin_mux),
      source_id_(source_id),
      conversion_cycles_(conversion_cycles)
{
    std::vector<u16> addrs = { 
        desc_.adcl_address, desc_.adch_address, desc_.adcsra_address, 
        desc_.adcsrb_address, desc_.admux_address, desc_.didr0_address,
        desc_.didr2_address, desc_.admuxb_address
    };
    std::sort(addrs.begin(), addrs.end());
    
    size_t ri = 0;
    ranges_.fill({0, 0});
    for (size_t i = 0; i < addrs.size(); ++i) {
        if (addrs[i] == 0) continue;
        if (ri > 0 && addrs[i] == ranges_[ri-1].end + 1) {
             ranges_[ri-1].end = addrs[i];
        } else {
             ranges_[ri++] = AddressRange{addrs[i], addrs[i]};
        }
    }
    trigger_select_register_ = (desc_.adcsrb_address != 0U) ? 1U : 0U;
}

std::string_view Adc::name() const noexcept { return name_; }

std::span<const AddressRange> Adc::mapped_ranges() const noexcept {
    size_t count = 0;
    while (count < ranges_.size() && ranges_[count].begin != 0) count++;
    return {ranges_.data(), count};
}

ClockDomain Adc::clock_domain() const noexcept
{
    return ClockDomain::adc;
}

void Adc::reset() noexcept {
    adcsra_ = desc_.adcsra_reset;
    adcsrb_ = desc_.adcsrb_reset;
    admux_ = desc_.admux_reset;
    admuxb_ = 0x00U;
    didr0_ = 0x00U;
    didr2_ = 0x00U;
    result_ = 0x00U;
    latched_result_ = 0x00U;
    adcl_read_ = false;
    converting_ = false;
    if (bus_) bus_->scheduler().cancel(adc_callback, this);
    pending_ = false;
    first_conversion_ = true;
    cycles_remaining_ = 0;
    auto_trigger_source_ = AutoTriggerSource::none;
    update_pin_ownership();
}

void Adc::tick(u64 elapsed_cycles) noexcept {
    if (!converting_) return;
    if (power_reduction_enabled()) {
        converting_ = false;
        adcsra_ &= ~desc_.adsc_mask;
        if (bus_) bus_->scheduler().cancel(adc_callback, this);
        return;
    }

    if (elapsed_cycles >= cycles_remaining_) {
        cycles_remaining_ = 0;
        complete_conversion();
    } else {
        cycles_remaining_ -= static_cast<u16>(elapsed_cycles);
    }
}

u8 Adc::read(u16 address) noexcept {
    if (address == desc_.adcl_address) {
        // H5: Latch high byte on ADCL read only if not already latched
        if (!adcl_read_) {
            latched_result_ = result_;
            adcl_read_ = true;
        }
        if (admux_ & desc_.adlar_mask)
            return static_cast<u8>((latched_result_ & 0x03U) << 6U);
        return static_cast<u8>(latched_result_ & 0xFFU);
    }
    if (address == desc_.adch_address) {
        // H5: Return latched value if ADCL was read since last ADCH read
        u16 val = adcl_read_ ? latched_result_ : result_;
        adcl_read_ = false;
        if (admux_ & desc_.adlar_mask)
            return static_cast<u8>((val >> 2U) & 0xFFU);
        return static_cast<u8>((val >> 8U) & 0xFFU);
    }
    if (address == desc_.adcsra_address) {
        const u8 valid_mask = desc_.aden_mask | desc_.adsc_mask | desc_.adate_mask | desc_.adif_mask | desc_.adie_mask | 0x07U;
        return adcsra_ & valid_mask;
    }
    if (address == desc_.adcsrb_address) return adcsrb_;
    if (address == desc_.admux_address) return admux_;
    if (desc_.admuxb_address != 0U && address == desc_.admuxb_address) return admuxb_;
    if (address == desc_.didr0_address) return didr0_;
    if (address == desc_.didr2_address) return didr2_;
    return 0x00U;
}

void Adc::write(u16 address, u8 value) noexcept {
    if (address == desc_.adcsra_address) {
        u8 old_val = adcsra_;
        adcsra_ = (adcsra_ & desc_.adif_mask) | (value & ~desc_.adif_mask);
        if (converting_) {
            adcsra_ |= desc_.adsc_mask;
        }
        if (value & desc_.adif_mask) {
            adcsra_ &= ~desc_.adif_mask; // Clear by writing 1
        }
        
        if ((adcsra_ & desc_.aden_mask) && !(old_val & desc_.aden_mask)) {
            first_conversion_ = true;
            update_pin_ownership();
        } else if (!(adcsra_ & desc_.aden_mask) && (old_val & desc_.aden_mask)) {
            update_pin_ownership();
            converting_ = false;
            if (bus_) bus_->scheduler().cancel(adc_callback, this);
            first_conversion_ = true;
        }
        
        if ((adcsra_ & desc_.adsc_mask) && !(old_val & desc_.adsc_mask)) {
            if (adcsra_ & desc_.aden_mask) {
                start_conversion();
            }
        }
        
        update_interrupt_pending();
    } else if (address == desc_.admux_address) {
        admux_ = value;
    } else if (desc_.admuxb_address != 0U && address == desc_.admuxb_address) {
        admuxb_ = value;
    } else if (address == desc_.adcsrb_address) {
        adcsrb_ = value;
        update_auto_trigger_source_from_register();
    } else if (address == desc_.didr0_address) {
        didr0_ = value;
        update_pin_ownership();
    } else if (address == desc_.didr2_address) {
        didr2_ = value;
        update_pin_ownership();
    }
}

bool Adc::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if ((adcsra_ & desc_.adie_mask) && (adcsra_ & desc_.adif_mask)) {
        request.vector_index = desc_.vector_index;
        request.source_id = source_id_;
        return true;
    }
    return false;
}

bool Adc::consume_interrupt_request(InterruptRequest& request) noexcept {
    if (pending_interrupt_request(request)) {
        adcsra_ &= ~desc_.adif_mask; // Clear flag on entry
        update_interrupt_pending();
        return true;
    }
    return false;
}

void Adc::start_conversion() noexcept {
    if (converting_) return;
    if (bus_) bus_->scheduler().cancel(adc_callback, this);
    converting_ = true;
    adcsra_ |= desc_.adsc_mask;
    
    if (conversion_cycles_ != 0U) {
        cycles_remaining_ = conversion_cycles_;
    } else {
        u32 conv_cycles = (first_conversion_ ? 25U : 13U);
        u32 prescaler = 1U << (adcsra_ & 0x7U);
        if ((adcsra_ & 0x7U) == 0U) prescaler = 2U;
        cycles_remaining_ = static_cast<u16>(conv_cycles * prescaler);
    }
    
    if (bus_) {
        bus_->scheduler().schedule(cycles_remaining_, adc_callback, this);
    }
    
    first_conversion_ = false;
}

void Adc::on_event(u64 cycle) noexcept {
    (void)cycle;
    // Conversion completed by tick(). No action needed here.
}

bool Adc::power_reduction_enabled() const noexcept {
    if (!bus_) return false;
    const auto& d = bus_->device();
    if (d.prr_address == 0U || d.pradc_bit == 0xFF) return false;
    return (bus_->read_data(d.prr_address) & (1 << d.pradc_bit)) != 0;
}

double Adc::get_voltage(u8 channel) const noexcept {
    u32 lookup_id = channel;

    // Use pin map to resolve the physical pin dedicated to this ADC channel
    if (pin_map_ && channel < desc_.adc_pin_address.size()) {
        const u16 addr = desc_.adc_pin_address[channel];
        const u8 bit = desc_.adc_pin_bit[channel];
        if (addr != 0) {
            if (auto ext_id = pin_map_->get_external_id_by_addr(addr, bit)) {
                lookup_id = *ext_id;
            }
        }
    }

    if (channel < local_channel_voltage_.size() && (local_channel_mask_ & static_cast<u16>(1U << channel)) != 0U) {
        return local_channel_voltage_[channel];
    }
    if (signal_bank_) {
        // Prefer physical pin external_id when driven; fall back to logical ADC channel
        // (written by avr_adc_bridge(channel=N) in SPICE co-simulation).
        if (lookup_id != channel && !signal_bank_->has_voltage(static_cast<u8>(lookup_id)) &&
            signal_bank_->has_voltage(channel)) {
            return signal_bank_->voltage(channel);
        }
        return signal_bank_->voltage(static_cast<u8>(lookup_id));
    }
    if (channel < local_channel_voltage_.size()) {
        return local_channel_voltage_[channel];
    }
    return 0.0;
}

void Adc::update_interrupt_pending() noexcept {
    InterruptRequest req;
    set_interrupt_pending(pending_interrupt_request(req));
}

void Adc::complete_conversion() noexcept {
    // Decode REFS1:0 (ADMUX[7:6]): 00=AREF, 01=AVCC, 11=internal reference (default 1.1V, configurable).
    // vref_ holds VCC/AVCC (set from operating voltage); AREF defaults to it.
    const u8 refs = static_cast<u8>((admux_ >> 6U) & 0x03U);
    const double eff_vref = (refs == 0x03U) ? desc_.internal_ref_voltage : vref_;
    if (!std::isfinite(eff_vref) || eff_vref <= 0.0) {
        result_ = 0;
        adcsra_ &= ~desc_.adsc_mask;
        adcsra_ |= desc_.adif_mask;
        update_interrupt_pending();
        converting_ = false;
        if (free_running_enabled()) start_conversion();
        return;
    }

    MuxMapping mapping = resolve_mux();
    // Raw MUX value for special internal channels (before table lookup).
    u8 raw_mux = static_cast<u8>(admux_ & 0x1FU);
    if (desc_.mux5_mask && (adcsrb_ & desc_.mux5_mask)) raw_mux |= 0x20U;
    double pos_v;
    const bool is_4bit_special = (raw_mux == 0x0EU || raw_mux == 0x0FU) && !mapping.differential;
    if (is_4bit_special && raw_mux == 0x0EU) {
        pos_v = 1.1;  // Bandgap reference (4-bit MUX), always single-ended
        mapping = {0, 0, 1.0f, false};
    } else if (raw_mux == 0x1EU) {
        pos_v = 1.1;  // Bandgap reference (5-bit MUX), always single-ended
        mapping = {0, 0, 1.0f, false};
    } else if (is_4bit_special && raw_mux == 0x0FU) {
        pos_v = 0.0;  // GND (4-bit MUX), always single-ended
        mapping = {0, 0, 1.0f, false};
    } else if (raw_mux == 0x1FU) {
        pos_v = 0.0;  // GND (5-bit MUX), always single-ended
        mapping = {0, 0, 1.0f, false};
    } else {
        pos_v = get_voltage(mapping.positive_channel);
    }
    double result_v = pos_v;

    if (mapping.differential) {
        double neg_v = get_voltage(mapping.negative_channel);
        result_v = ((pos_v - neg_v) * mapping.gain) / eff_vref;
        if (!std::isfinite(result_v)) {
            result_ = 0;
        } else {
            // Differential results are 2's complement 10-bit (-512 to 511)
            i16 result = static_cast<i16>(std::clamp(result_v * 512.0, -512.0, 511.0));
            result_ = static_cast<u16>(result) & 0x3FFU;
        }
    } else {
        // Single-ended results are unsigned 10-bit (0 to 1023)
        if (!std::isfinite(result_v)) {
            result_ = 0;
        } else {
            result_ = static_cast<u16>(std::clamp((result_v / eff_vref) * 1024.0, 0.0, 1023.0));
        }
    }
    
    // In free-running mode, ADSC stays set (hardware behavior).
    // Only clear it for single-shot conversions.
    if (!free_running_enabled()) {
        adcsra_ &= ~desc_.adsc_mask;
    }
    adcsra_ |= desc_.adif_mask;
    update_interrupt_pending();
    converting_ = false;

    if (free_running_enabled()) {
        start_conversion();
    }
}

Adc::MuxMapping Adc::resolve_mux() const noexcept {
    u8 mux = (admux_ & 0x1FU);
    if (desc_.mux5_mask && (adcsrb_ & desc_.mux5_mask)) mux |= 0x20U; // Add MUX5

    if (mux < desc_.mux_table.size()) {
        const auto& entry = desc_.mux_table[mux];
        if (entry.positive_channel != 0xFFU) {
            return { entry.positive_channel, entry.negative_channel, entry.gain, entry.differential };
        }
    }

    // Default to single ended if unknown or unconfigured
    return { static_cast<u8>(mux & 0x3FU), 0, 1.0f, false };
}

void Adc::update_pin_ownership() noexcept {
    if (!pin_mux_) return;

    const bool enabled = (adcsra_ & desc_.aden_mask);
    for (std::size_t i = 0; i < desc_.adc_pin_address.size(); ++i) {
        const u16 pin_addr = desc_.adc_pin_address[i];
        const u8 pin_bit = desc_.adc_pin_bit[i];
        if (pin_addr == 0) continue;

        if (enabled) {
            pin_mux_->claim_pin_by_address(pin_addr, pin_bit, PinOwner::adc);
        } else {
            pin_mux_->release_pin_by_address(pin_addr, pin_bit, PinOwner::adc);
        }
    }
}

void Adc::bind_signal_bank(const AnalogSignalBank& signal_bank) noexcept {
    signal_bank_ = &signal_bank;
    local_channel_mask_ = 0U;
}

void Adc::bind_pin_map(const PinMap& pin_map) noexcept {
    pin_map_ = &pin_map;
}

void Adc::select_auto_trigger_source(AutoTriggerSource source) noexcept {
    auto_trigger_source_ = source;
    if (desc_.adts_mask == 0U) return;
    const unsigned shift = std::countr_zero(static_cast<unsigned>(desc_.adts_mask));
    for (std::size_t i = 0; i < desc_.auto_trigger_map.size(); ++i) {
        if (desc_.auto_trigger_map[i] == source) {
            adcsrb_ = static_cast<u8>((adcsrb_ & ~desc_.adts_mask) | ((static_cast<unsigned>(i) << shift) & desc_.adts_mask));
            return;
        }
    }
}

void Adc::connect_comparator_auto_trigger(AnalogComparator& comparator) noexcept {
    comparator.connect_adc_auto_trigger(*this);
}

void Adc::connect_external_interrupt_0_auto_trigger(ExtInterrupt& ext_interrupt) noexcept {
    ext_interrupt.connect_adc_auto_trigger(*this);
}

void Adc::connect_timer_compare_auto_trigger(Timer8& timer) noexcept {
    timer.connect_adc_auto_trigger(*this);
}

void Adc::connect_timer_overflow_auto_trigger(Timer8& timer) noexcept {
    timer.connect_adc_overflow_auto_trigger(*this);
}

void Adc::set_channel_voltage(u8 channel, double voltage_volts) noexcept {
    if (channel < local_channel_voltage_.size()) {
        local_channel_voltage_[channel] = voltage_volts;
        local_channel_mask_ |= static_cast<u16>(1U << channel);
    }
}

bool Adc::auto_trigger_enabled() const noexcept {
    return (adcsra_ & desc_.aden_mask) && (adcsra_ & desc_.adate_mask);
}

bool Adc::free_running_enabled() const noexcept {
    return auto_trigger_enabled() && (auto_trigger_source_ == AutoTriggerSource::free_running);
}

Adc::AutoTriggerSource Adc::resolve_auto_trigger_source(u8 selector) const noexcept {
    if (desc_.adts_mask == 0U) return AutoTriggerSource::none;
    // Normalize to zero-based index: shift right by the position of the lowest set bit.
    // This handles ADTS at any bit offset (e.g., bits [5:3] → shift by 3).
    u8 shift = std::countr_zero(static_cast<unsigned>(desc_.adts_mask));
    u8 index = (selector >> shift) & (desc_.adts_mask >> shift);
    return desc_.auto_trigger_map[index];
}

void Adc::update_auto_trigger_source_from_register() noexcept {
    auto_trigger_source_ = resolve_auto_trigger_source(adcsrb_ & desc_.adts_mask);
}

void Adc::restart_free_running_conversion() noexcept {
    if (free_running_enabled()) {
        start_conversion();
    }
}

void Adc::notify_auto_trigger(AutoTriggerSource source) noexcept {
    if (source == AutoTriggerSource::none) return;
    if (auto_trigger_enabled() && source == auto_trigger_source_) {
        start_conversion();
    }
}

} // namespace vioavr::core
