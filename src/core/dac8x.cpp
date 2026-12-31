#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/vref.hpp"
#include "vioavr/core/dac8x.hpp"
#include "vioavr/core/analog_signal_bank.hpp"

namespace vioavr::core {

Dac8x::Dac8x(const Dac8xDescriptor& desc, u8 instance_index) noexcept
    : desc_(desc), instance_index_(instance_index)
{
    if (desc_.ctrla_address != 0 && desc_.data_address != 0) {
        ranges_[0] = {desc_.ctrla_address, static_cast<u16>(desc_.data_address + (desc_.is_10bit ? 1U : 0U))};
    }
}

std::span<const AddressRange> Dac8x::mapped_ranges() const noexcept {
    if (desc_.ctrla_address != 0) return ranges_;
    return {};
}

void Dac8x::reset() noexcept {
    ctrla_ = 0;
    data_ = 0;
    data_h_ = 0;
    cycles_remaining_ = 0;
    converting_ = false;
}

void Dac8x::start_conversion() {
    if (!(ctrla_ & 0x01)) return;
    if (converting_) return;
    converting_ = true;
    cycles_remaining_ = 1;
}

double Dac8x::output_voltage() const noexcept {
    const double eff_vref = vref_periph_ ? vref_periph_->dac0_reference_voltage(vref_) : vref_;
    if (desc_.is_10bit) {
        const u16 code10 = static_cast<u16>((static_cast<u16>(data_h_) << 2U) | ((data_ >> 6U) & 0x03U));
        return static_cast<double>(code10) * eff_vref / 1024.0;
    }
    return static_cast<double>(data_) * eff_vref / 256.0;
}

void Dac8x::complete_conversion() {
    double vout = output_voltage();
    if (signal_bank_) {
        signal_bank_->set_voltage(64 + instance_index_, vout);
    }
    // OUTEN (CTRLA bit 6 = 0x40) drives output pin voltage when configured
    if ((ctrla_ & 0x01U) && (ctrla_ & 0x40U) && pin_mux_ && desc_.out_pin_address != 0U && desc_.out_pin_bit < 8U) {
        pin_mux_->claim_pin_by_address(desc_.out_pin_address, desc_.out_pin_bit, PinOwner::dac);
        pin_mux_->update_analog_pin_by_address(desc_.out_pin_address, desc_.out_pin_bit, PinOwner::dac, vout);
    }
    converting_ = false;
}

void Dac8x::tick(u64 elapsed_cycles) noexcept {
    if (!converting_) return;
    if (cycles_remaining_ > elapsed_cycles) {
        cycles_remaining_ -= static_cast<u16>(elapsed_cycles);
        return;
    }
    cycles_remaining_ = 0;
    complete_conversion();
}

u8 Dac8x::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.data_address) return desc_.is_10bit ? static_cast<u8>(data_ & 0xC0U) : data_;
    if (desc_.is_10bit && address == desc_.data_address + 1U) return data_h_;
    return 0;
}

void Dac8x::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        ctrla_ = value;
        if (!(ctrla_ & 0x01U)) {
            converting_ = false;
            cycles_remaining_ = 0;
        }
        if (pin_mux_ && desc_.out_pin_address != 0U && desc_.out_pin_bit < 8U) {
            if ((ctrla_ & 0x01U) && (ctrla_ & 0x40U)) {
                pin_mux_->claim_pin_by_address(desc_.out_pin_address, desc_.out_pin_bit, PinOwner::dac);
                pin_mux_->update_analog_pin_by_address(desc_.out_pin_address, desc_.out_pin_bit, PinOwner::dac, output_voltage());
            } else {
                pin_mux_->release_pin_by_address(desc_.out_pin_address, desc_.out_pin_bit, PinOwner::dac);
            }
        }
    } else if (address == desc_.data_address) {
        data_ = desc_.is_10bit ? static_cast<u8>(value & 0xC0U) : value;
        if (!desc_.is_10bit) start_conversion();
    } else if (desc_.is_10bit && address == desc_.data_address + 1U) {
        data_h_ = value;
        start_conversion();
    }
}

} // namespace vioavr::core
