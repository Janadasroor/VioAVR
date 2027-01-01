#include "vioavr/core/zcd.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include "vioavr/core/memory_bus.hpp"

namespace vioavr::core {

Zcd::Zcd(const ZcdDescriptor& desc, u8 instance_index) noexcept
    : desc_(desc), instance_index_(instance_index) {
    if (desc_.ctrla_address != 0) {
        u16 min_addr = desc_.ctrla_address;
        u16 max_addr = desc_.ctrla_address;
        if (desc_.intctrl_address != 0) {
            if (desc_.intctrl_address < min_addr) min_addr = desc_.intctrl_address;
            if (desc_.intctrl_address > max_addr) max_addr = desc_.intctrl_address;
        }
        if (desc_.status_address != 0) {
            if (desc_.status_address < min_addr) min_addr = desc_.status_address;
            if (desc_.status_address > max_addr) max_addr = desc_.status_address;
        }
        if (max_addr < static_cast<u16>(desc_.ctrla_address + 3)) {
            max_addr = static_cast<u16>(desc_.ctrla_address + 3);
        }
        ranges_[0] = {min_addr, max_addr};
    }
}

std::span<const AddressRange> Zcd::mapped_ranges() const noexcept {
    return {ranges_.data(), desc_.ctrla_address != 0 ? 1U : 0U};
}

void Zcd::update_interrupt_pending() noexcept {
    set_interrupt_pending(int_pending_ && (status_ & 0x01U) && (intctrl_ & 0x03U) != 0U && desc_.vector_index != 0xFF);
}

void Zcd::reset() noexcept {
    ctrla_ = 0;
    intctrl_ = 0;
    status_ = 0;
    int_pending_ = false;
    sampled_ = false;
    update_interrupt_pending();
}

void Zcd::set_state(bool high) noexcept {
    const bool inverted = (ctrla_ & 0x08U) != 0U;
    const bool state_bit = inverted ? !high : high;
    const bool old = (status_ & 0x10U) != 0U;
    if (state_bit == old) return;
    if (state_bit) status_ |= 0x10U;
    else status_ &= ~0x10U;
    if (!(ctrla_ & 0x01U)) return;
    u8 edge = intctrl_ & 0x03U;
    // INTMODE: 0=NONE, 1=RISING, 2=FALLING, 3=BOTH
    bool fire = (edge == 0x01U && state_bit && !old) ||
                (edge == 0x02U && !state_bit && old) ||
                (edge == 0x03U);
    if (fire) {
        status_ |= 0x01U;
        int_pending_ = true;
        update_interrupt_pending();
    }
}

void Zcd::sample_analog() {
    if (!signal_bank_) return;
    double vin = signal_bank_->voltage(input_channel_);
    double vth = (ctrla_ & 0x04U) ? 1.5 : vdd_ * 0.5;
    bool high = vin >= vth;
    if (!sampled_) {
        sampled_ = true;
        const bool inverted = (ctrla_ & 0x08U) != 0U;
        const bool state_bit = inverted ? !high : high;
        if (state_bit) status_ |= 0x10U;
        else status_ &= ~0x10U;
        return;
    }
    set_state(high);
}

void Zcd::tick(u64) noexcept {
    sample_analog();
}

bool Zcd::on_external_pin_change(u16 pin_address, u8 bit_index, PinLevel level) noexcept {
    if (pin_address != desc_.pin_address || bit_index != desc_.pin_bit)
        return false;
    set_state(level == PinLevel::high);
    return true;
}

u8 Zcd::read(u16 address) noexcept {
    if (desc_.ctrla_address != 0U && address == desc_.ctrla_address) return ctrla_;
    if (desc_.intctrl_address != 0U && address == desc_.intctrl_address) return intctrl_;
    if (desc_.status_address != 0U && address == desc_.status_address) return status_;
    if (desc_.ctrla_address != 0U && desc_.intctrl_address == 0U && address == static_cast<u16>(desc_.ctrla_address + 2U)) return intctrl_;
    if (desc_.ctrla_address != 0U && desc_.status_address == 0U && address == static_cast<u16>(desc_.ctrla_address + 3U)) return status_;
    return 0;
}

void Zcd::write(u16 address, u8 value) noexcept {
    if (desc_.ctrla_address != 0U && address == desc_.ctrla_address) {
        ctrla_ = value & 0xFFU;
        return;
    }
    if ((desc_.intctrl_address != 0U && address == desc_.intctrl_address) ||
        (desc_.ctrla_address != 0U && desc_.intctrl_address == 0U && address == static_cast<u16>(desc_.ctrla_address + 2U))) {
        intctrl_ = value & 0x03U;
        int_pending_ = (intctrl_ != 0U) && ((status_ & 0x01U) != 0U);
        update_interrupt_pending();
        return;
    }
    if ((desc_.status_address != 0U && address == desc_.status_address) ||
        (desc_.ctrla_address != 0U && desc_.status_address == 0U && address == static_cast<u16>(desc_.ctrla_address + 3U))) {
        status_ &= static_cast<u8>(~(value & 0x01U));
        int_pending_ = (intctrl_ != 0U) && ((status_ & 0x01U) != 0U);
        update_interrupt_pending();
        return;
    }
}

bool Zcd::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if (int_pending_ && (status_ & 0x01U) && (intctrl_ & 0x03U) != 0U && desc_.vector_index != 0xFF) {
        request.vector_index = desc_.vector_index;
        return true;
    }
    return false;
}

bool Zcd::consume_interrupt_request(InterruptRequest& request) noexcept {
    if (int_pending_ && (status_ & 0x01U) && (intctrl_ & 0x03U) != 0U && desc_.vector_index != 0xFF) {
        request.vector_index = desc_.vector_index;
        int_pending_ = false;
        update_interrupt_pending();
        return true;
    }
    return false;
}

} // namespace vioavr::core
