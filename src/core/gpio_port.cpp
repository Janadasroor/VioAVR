#include "vioavr/core/gpio_port.hpp"
#include <cmath>
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/memory_bus.hpp"
#include <algorithm>

namespace vioavr::core {

GpioPort::GpioPort(const std::string_view name, const u16 base_address, PinMux& pin_mux) noexcept
    : GpioPort(name, base_address, static_cast<u16>(base_address + 1U), static_cast<u16>(base_address + 2U), pin_mux)
{
}

GpioPort::GpioPort(std::string_view name, u16 pin_address, u16 ddr_address, u16 port_address, PinMux& pin_mux) noexcept
    : pin_mux_(&pin_mux),
      name_(name),
      desc_{name, pin_address, ddr_address, port_address},
      ranges_({AddressRange{pin_address, pin_address}, AddressRange{ddr_address, ddr_address}, AddressRange{port_address, port_address}}),
      num_ranges_(3U)
{
    if (name_.length() >= 5 && name_.starts_with("PORT")) {
        port_idx_ = static_cast<u8>(name_[4] - 'A');
        pin_mux_->register_port(pin_address, port_idx_);
        pin_mux_->register_port(ddr_address, port_idx_);
        pin_mux_->register_port(port_address, port_idx_);
    }
}

GpioPort::GpioPort(const PortDescriptor& desc, PinMux& pin_mux) noexcept
    : pin_mux_(&pin_mux),
      name_(desc.name),
      desc_(desc)
{
    // Infer port index from name (e.g., "PORTA" -> 0)
    if (name_.length() >= 5 && name_.starts_with("PORT")) {
        port_idx_ = static_cast<u8>(name_[4] - 'A');
        
        // Find all non-zero addresses in descriptor
        std::vector<u16> addrs = { 
            desc_.pin_address, desc_.ddr_address, desc_.port_address,
            desc_.dirset_address, desc_.dirclr_address, desc_.dirtgl_address,
            desc_.outset_address, desc_.outclr_address, desc_.outtgl_address
        };
        if (desc_.intflags_address != 0U) {
            addrs.push_back(desc_.intflags_address);
        }
        for (u8 i=0; i<8; ++i) {
            if (desc_.pin_ctrl_base) addrs.push_back(desc_.pin_ctrl_base + i);
        }
        if (desc_.vport_base != 0xFFFFU) {
            addrs.push_back(desc_.vport_base + 0); // VPORT DIR
            addrs.push_back(desc_.vport_base + 1); // VPORT OUT
            addrs.push_back(desc_.vport_base + 2); // VPORT IN
            addrs.push_back(desc_.vport_base + 3); // VPORT INTFLAGS
        }
        
        std::sort(addrs.begin(), addrs.end());
        addrs.erase(std::unique(addrs.begin(), addrs.end()), addrs.end());
        
        AddressRange prev = {0xFFFF, 0xFFFF};
        size_t ri = 0;
        for (u16 addr : addrs) {
            if (addr == 0 && desc_.vport_base != 0) continue;
            
            // Register address in PinMux so claim_pin_by_address works
            pin_mux_->register_port(addr, port_idx_);

            if (ri > 0 && addr == prev.end + 1) {
                ranges_[ri - 1].end = addr;
                prev.end = addr;
            } else if (ri < ranges_.size()) {
                ranges_[ri] = {addr, addr};
                prev = ranges_[ri];
                ri++;
            }
        }
        num_ranges_ = static_cast<u8>(ri);
    }
}

std::string_view GpioPort::name() const noexcept
{
    return name_;
}

std::span<const AddressRange> GpioPort::mapped_ranges() const noexcept
{
    return std::span<const AddressRange>(ranges_.data(), num_ranges_);
}

void GpioPort::reset() noexcept
{
    ddr_ = 0U;
    port_ = 0U;
    pin_ = 0U;
    pin_latched_ = 0U;
    external_levels_ = 0U;
    prev_external_levels_ = 0U;
    external_driven_mask_ = 0U;
    pending_changes_mask_ = 0U;
    intflags_ = 0U;
    update_interrupt_state();
    pin_ctrl_.fill(0U);
    level_irq_mask_ = 0U;

    if (pin_mux_) {
        for (u8 i = 0; i < 8; ++i) {
            pin_mux_->claim_pin(port_idx_, i, PinOwner::gpio);
        }
    }
    update_pin_latched();
}

void GpioPort::tick(const u64 elapsed_cycles) noexcept
{
    (void)elapsed_cycles;
    if ((analog_active_mask_ | level_irq_mask_) == 0U) {
        return;
    }

    if (analog_active_mask_ != 0U) {
        sample_levels();
    }

    // Level-sensitive interrupt retriggering (ISC=0x05: low level)
    if (level_irq_mask_ != 0U) {
        u8 mask = level_irq_mask_;
        while (mask != 0U) {
            const u8 i = static_cast<u8>(__builtin_ctz(mask));
            mask = static_cast<u8>(mask & (mask - 1U));
            const u8 bit = static_cast<u8>(1U << i);
            const bool inven = (pin_ctrl_[i] & 0x80U) != 0U;
            const bool pullupen = (pin_ctrl_[i] & 0x08U) != 0U;
            const bool ext_driven = (external_driven_mask_ & bit) != 0U;
            const bool raw_high = ext_driven ? ((external_levels_ & bit) != 0U)
                : (pullupen || ((port_ & bit) != 0U));
            const bool eff_high = inven ? !raw_high : raw_high;
            if (!eff_high && (intflags_ & bit) == 0U) {
                intflags_ |= bit;
                update_interrupt_state();
            }
        }
    }
}

u8 GpioPort::read(const u16 address) noexcept
{
    const bool is_rmw = (bus_ != nullptr && bus_->in_rmw());

    if (address == desc_.pin_address) {
        if (is_rmw) return 0x00U;
        update_pin_latched();
        return pin_latched_;
    }
    if (address == desc_.ddr_address) return ddr_;
    if (address == desc_.port_address) return port_;
    if (desc_.intflags_address != 0U && address == desc_.intflags_address) return intflags_;
    
    if (desc_.pin_ctrl_base != 0U && address >= desc_.pin_ctrl_base && address < desc_.pin_ctrl_base + 8) {
        return pin_ctrl_[address - desc_.pin_ctrl_base];
    }
    
    // Mega-0 Aliases (DIR and OUT reads)
    if ((desc_.dirset_address != 0U && address == desc_.dirset_address) ||
        (desc_.dirclr_address != 0U && address == desc_.dirclr_address) ||
        (desc_.dirtgl_address != 0U && address == desc_.dirtgl_address)) return ddr_;
    if ((desc_.outset_address != 0U && address == desc_.outset_address) ||
        (desc_.outclr_address != 0U && address == desc_.outclr_address) ||
        (desc_.outtgl_address != 0U && address == desc_.outtgl_address)) return port_;
    
    // VPORT
    if (desc_.vport_base != 0xFFFFU) {
        if (address == desc_.vport_base + 0) return ddr_;
        if (address == desc_.vport_base + 1) return port_;
        if (address == desc_.vport_base + 2) {
            if (is_rmw) return 0x00U;
            update_pin_latched();
            return pin_latched_;
        }
        if (address == desc_.vport_base + 3) return intflags_;
    }
    return 0U;
}

void GpioPort::write(const u16 address, const u8 value) noexcept
{
    auto apply_port = [&](u8 new_val) {
        const u8 changed = static_cast<u8>(port_ ^ new_val);
        port_ = new_val;
        pending_changes_mask_ |= static_cast<u8>(changed & ddr_);
        if (pending_changes_mask_ != 0U && bus_ != nullptr) {
            bus_->mark_pin_change_pending();
        }
        update_pin_latched();
    };
    auto apply_ddr = [&](u8 new_ddr) {
        const u8 old_eff = static_cast<u8>((ddr_ & port_) | (~ddr_ & external_levels_));
        ddr_ = new_ddr;
        const u8 new_eff = static_cast<u8>((ddr_ & port_) | (~ddr_ & external_levels_));
        const u8 output_changed = static_cast<u8>(old_eff ^ new_eff);
        if (output_changed != 0U) {
            pending_changes_mask_ |= output_changed;
            if (bus_ != nullptr) {
                bus_->mark_pin_change_pending();
            }
        }
        update_pin_latched();
    };

    if (address == desc_.pin_address) {
        apply_port(static_cast<u8>(port_ ^ value));
        return; // Writing to PIN toggles
    }
    if (address == desc_.ddr_address) { apply_ddr(value); return; }
    if (address == desc_.port_address) { apply_port(value); return; }
    if (desc_.intflags_address != 0U && address == desc_.intflags_address) {
        intflags_ &= static_cast<u8>(~value);
        update_interrupt_state();
        return;
    }

    if (desc_.pin_ctrl_base != 0U && address >= desc_.pin_ctrl_base && address < desc_.pin_ctrl_base + 8) {
        const u8 idx = static_cast<u8>(address - desc_.pin_ctrl_base);
        pin_ctrl_[idx] = value;
        const u8 bit = static_cast<u8>(1U << idx);
        if ((value & 0x07U) == 0x05U) {
            level_irq_mask_ |= bit;
            const bool inven = (value & 0x80U) != 0U;
            const bool raw_high = (external_levels_ & bit) != 0U;
            const bool eff_high = inven ? !raw_high : raw_high;
            if (!eff_high && (intflags_ & bit) == 0U) {
                intflags_ |= bit;
                update_interrupt_state();
            }
        } else {
            level_irq_mask_ &= static_cast<u8>(~bit);
        }
        update_pin_latched();
        return;
    }
    
    // Mega-0
    if (desc_.dirset_address != 0U && address == desc_.dirset_address) { apply_ddr(static_cast<u8>(ddr_ | value)); return; }
    if (desc_.dirclr_address != 0U && address == desc_.dirclr_address) { apply_ddr(static_cast<u8>(ddr_ & ~value)); return; }
    if (desc_.dirtgl_address != 0U && address == desc_.dirtgl_address) { apply_ddr(static_cast<u8>(ddr_ ^ value)); return; }
    
    if (desc_.outset_address != 0U && address == desc_.outset_address) { apply_port(static_cast<u8>(port_ | value)); return; }
    if (desc_.outclr_address != 0U && address == desc_.outclr_address) { apply_port(static_cast<u8>(port_ & ~value)); return; }
    if (desc_.outtgl_address != 0U && address == desc_.outtgl_address) { apply_port(static_cast<u8>(port_ ^ value)); return; }
    
    // VPORT
    if (desc_.vport_base != 0xFFFFU) {
        if (address == desc_.vport_base + 0) { apply_ddr(value); return; }
        if (address == desc_.vport_base + 1) { apply_port(value); return; }
        if (address == desc_.vport_base + 2) { apply_port(static_cast<u8>(port_ ^ value)); return; }
        if (address == desc_.vport_base + 3) { intflags_ &= static_cast<u8>(~value); update_interrupt_state(); return; }
    }
}

bool GpioPort::consume_pin_change(PinStateChange& change) noexcept
{
    if (pending_changes_mask_ == 0U) {
        return false;
    }

    u8 mask = pending_changes_mask_;
    for (u8 i = 0; i < 8; ++i) {
        if ((mask & (1U << i)) != 0U) {
            change.port_name = name_;
            change.bit_index = i;
            change.level = (port_ & (1U << i)) != 0U;
            change.cycle_stamp = bus_ ? bus_->cpu_cycles() : 0;
            change.change_mask = (1U << i);
            pending_changes_mask_ &= ~(1U << i);
            return true;
        }
    }
    pending_changes_mask_ = 0;
    return false;
}

bool GpioPort::pending_interrupt_request(InterruptRequest& request) const noexcept
{
    if (intflags_ == 0U) return false;
    if (desc_.vector_index == 0xFFU) return false;
    
    request.vector_index = desc_.vector_index;
    request.source_id = 0; // Not used for GPIO
    return true;
}

bool GpioPort::consume_interrupt_request(InterruptRequest& request) noexcept
{
    if (pending_interrupt_request(request)) {
        // Flags are NOT cleared automatically on consume for PORT interrupts on Mega-0
        // They must be cleared by software (writing 1 to INTFLAGS)
        return true;
    }
    return false;
}

bool GpioPort::on_external_pin_change(u16 pin_address, u8 bit_index, PinLevel level) noexcept
{
    if (pin_address != desc_.pin_address) return false;
    if (bit_index >= 8) return false;

    const u8 mask = (1U << bit_index);
    const u8 old_levels = external_levels_;
    external_driven_mask_ |= mask;
    
    if (level == PinLevel::high) {
        external_levels_ |= mask;
    } else {
        external_levels_ &= static_cast<u8>(~mask);
    }

    // Interrupt triggering (AVR8X)
    const u8 isc = pin_ctrl_[bit_index] & 0x07U;
    const bool inven = (pin_ctrl_[bit_index] & 0x80U) != 0U;
    const bool raw_is_high = (level == PinLevel::high);
    const bool raw_was_high = (old_levels & mask) != 0U;
    const bool is_high = inven ? !raw_is_high : raw_is_high;
    const bool was_high = inven ? !raw_was_high : raw_was_high;
    
    // ISC 0=INTDISABLE, 4=INPUT_DISABLE (buffer off)
    if (isc != 0x00U && isc != 0x04U) {
        bool trigger = false;
        if (isc == 0x01U) trigger = (is_high != was_high); // BOTHEDGES
        else if (isc == 0x02U) trigger = (is_high && !was_high); // RISING
        else if (isc == 0x03U) trigger = (!is_high && was_high); // FALLING
        else if (isc == 0x05U) trigger = !is_high; // LEVEL (Low)

        if (trigger) {
            intflags_ |= mask;
            update_interrupt_state();
        } else if (isc == 0x05U && !is_high && (intflags_ & mask) == 0U) {
            // Level-sensitive: retrigger while pin is low
            intflags_ |= mask;
            update_interrupt_state();
        }
    }

    if (old_levels != external_levels_) {
        prev_external_levels_ = old_levels;
        update_pin_latched();
        return true;
    }
    
    return false;
}

void GpioPort::set_input_levels(const u8 levels) noexcept
{
    const u8 old_levels = external_levels_;
    const u8 old_driven = external_driven_mask_;
    external_levels_ = levels;
    external_driven_mask_ = 0xFFU;
    bool intflags_changed = false;
    for (u8 i = 0; i < 8; ++i) {
        const u8 mask = static_cast<u8>(1U << i);
        const u8 isc = pin_ctrl_[i] & 0x07U;
        if (isc == 0x00U || isc == 0x04U) continue;
        const bool inven = (pin_ctrl_[i] & 0x80U) != 0U;
        const bool pullupen = (pin_ctrl_[i] & 0x08U) != 0U;
        const bool ext_driven = (old_driven & mask) != 0U;
        const bool raw_is_high = (levels & mask) != 0U;
        const bool raw_was_high = ext_driven ? ((old_levels & mask) != 0U)
                                             : (pullupen || ((port_ & mask) != 0U));
        const bool is_high = inven ? !raw_is_high : raw_is_high;
        const bool was_high = inven ? !raw_was_high : raw_was_high;
        bool trigger = false;
        if (isc == 0x01U) trigger = (is_high != was_high);
        else if (isc == 0x02U) trigger = (is_high && !was_high);
        else if (isc == 0x03U) trigger = (!is_high && was_high);
        else if (isc == 0x05U) trigger = !is_high && ((ddr_ & mask) == 0U);
        if (trigger && (intflags_ & mask) == 0U) {
            intflags_ |= mask;
            intflags_changed = true;
        }
    }
    if (intflags_changed) {
        update_interrupt_state();
    }
    if (old_levels != external_levels_) {
        prev_external_levels_ = old_levels;
    }
    update_pin_latched();
}

void GpioPort::update_pin_latched() noexcept
{
    u8 next_pin = 0;
    for (u8 i = 0; i < 8; ++i) {
        const u8 ctrl = pin_ctrl_[i];
        const bool inven = (ctrl & 0x80U) != 0U;
        const bool pullupen = (ctrl & 0x08U) != 0U;
        const u8 isc = (ctrl & 0x07U);
        const bool input_disabled = (isc == 0x04U);

        bool is_out = (ddr_ & (1U << i)) != 0U;
        bool port_level = (port_ & (1U << i)) != 0U;
        
        // For output pins: PinMux reflects the PORT register (intended output level).
        // For input pins:  PinMux reflects the actual external voltage, so that
        // peripherals reading the pin level (e.g., TWI ACK) get the bus voltage,
        // not the PORT register value.
        bool level = is_out ? port_level : ((external_levels_ & (1U << i)) != 0U);
        
        // Output inversion
        if (inven && is_out) level = !level;

        // Pull-up logic
        bool pullup = false;
        if (desc_.pin_ctrl_base != 0) {
            // Modern AVR (Mega-0 / AVR8X)
            pullup = !is_out && pullupen;
        } else {
            // Classic AVR (ATmega328P, etc.)
            pullup = !is_out && port_level;
        }
 
        // Notify PinMux of GPIO's intended state
        if (pin_mux_) {
            pin_mux_->update_pin(port_idx_, i, PinOwner::gpio, is_out, level, pullup);
            
            // Read back effective state
            auto state = pin_mux_->get_state(port_idx_, i);
            const u8 bit = static_cast<u8>(1U << i);
            bool pin_val = (external_levels_ & bit) != 0U;
            if (state.is_output) {
                pin_val = state.drive_level;
            } else if ((external_driven_mask_ & bit) == 0U && state.pullup_enabled) {
                pin_val = true;
            }

            // Input inversion and disable
            if (!input_disabled) {
                if (inven && !state.is_output) pin_val = !pin_val;
                if (pin_val) next_pin |= (1U << i);
            }
        } else {
            // Fallback if no PinMux
            bool pin_val = false;
            if (is_out) {
                pin_val = level;
            } else {
                pin_val = (external_levels_ & (1U << i)) != 0U;
                if (!pin_val && pullup) pin_val = true;
            }

            if (!input_disabled) {
                if (inven && !is_out) pin_val = !pin_val;
                if (pin_val) next_pin |= (1U << i);
            }
        }
    }

    if (next_pin != pin_latched_) {
        pin_latched_ = next_pin;
        if (bus_ != nullptr) {
            bus_->mark_pin_change_pending();
        }
    }
}

void GpioPort::bind_input_signal(const u8 bit_index, const AnalogSignalBank& bank, const u8 channel,
                                 DigitalThresholdConfig threshold) noexcept
{
    if (bit_index >= 8) return;
    
    // Adapt default thresholds to device's datasheet factors if attached to a bus
    if (threshold.use_device_defaults && bus_ != nullptr) {
        threshold.low_threshold = bus_->device().vil_factor;
        threshold.high_threshold = bus_->device().vih_factor;
    }
    threshold.use_device_defaults = false;
    
    pin_bindings_[bit_index] = {
        .bank = &bank,
        .channel = channel,
        .threshold = threshold,
        .active = true
    };
    has_analog_binding_[bit_index] = true;
    analog_active_mask_ |= static_cast<u8>(1U << bit_index);
    if (bus_ != nullptr) {
        bus_->register_ticking_peripheral(*this);
    }
    (void)sample_levels();
}

void GpioPort::set_input_voltage(const u8 bit_index, const double normalized_voltage) noexcept
{
    if (bit_index >= 8) return;
    pin_voltages_[bit_index] = normalized_voltage;
    has_voltage_input_[bit_index] = true;
    analog_active_mask_ |= static_cast<u8>(1U << bit_index);
    
    if (bus_ != nullptr) {
        bus_->register_ticking_peripheral(*this);
    }
    
    auto threshold = pin_bindings_[bit_index].threshold;
    if ((!pin_bindings_[bit_index].active || threshold.use_device_defaults) && bus_ != nullptr) {
        threshold.low_threshold = bus_->device().vil_factor;
        threshold.high_threshold = bus_->device().vih_factor;
    }
    apply_pin_voltage(bit_index, normalized_voltage, threshold);
}

u8 GpioPort::sample_levels() noexcept
{
    for (u8 i = 0; i < 8; ++i) {
        if (has_analog_binding_[i]) {
            const double voltage = pin_bindings_[i].bank->voltage(pin_bindings_[i].channel);
            auto threshold = pin_bindings_[i].threshold;
            if (threshold.use_device_defaults && bus_ != nullptr) {
                threshold.low_threshold = bus_->device().vil_factor;
                threshold.high_threshold = bus_->device().vih_factor;
            }
            apply_pin_voltage(i, voltage, threshold);
        } else if (has_voltage_input_[i]) {
            auto threshold = pin_bindings_[i].threshold;
            if (threshold.use_device_defaults && bus_ != nullptr) {
                threshold.low_threshold = bus_->device().vil_factor;
                threshold.high_threshold = bus_->device().vih_factor;
            }
            apply_pin_voltage(i, pin_voltages_[i], threshold);
        }
    }
    return pin_latched_;
}

void GpioPort::apply_pin_voltage(const u8 bit_index, const double voltage, const DigitalThresholdConfig threshold) noexcept
{
    if (bit_index >= 8) return;
    const u8 bit = static_cast<u8>(1U << bit_index);
    external_driven_mask_ |= bit;
    const double clamped = (!std::isfinite(voltage) || voltage < 0.0) ? 0.0 : (voltage > 1.0) ? 1.0 : voltage;
    const bool current_level = (external_levels_ & bit) != 0U;
    const bool next_level = apply_schmitt_threshold(current_level, clamped, threshold);
    
    if (current_level != next_level) {
        u8 levels = external_levels_;
        if (next_level) levels |= bit;
        else levels &= static_cast<u8>(~bit);
        set_input_levels(levels);
    }
}

void GpioPort::update_interrupt_state() noexcept
{
    const bool pending = (intflags_ != 0U && desc_.vector_index != 0xFFU);
    set_interrupt_pending(pending);
}

}  // namespace vioavr::core
