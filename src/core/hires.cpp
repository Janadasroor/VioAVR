#include "vioavr/core/hires.hpp"

namespace vioavr::core {

Hires::Hires(std::string name, const HiresDescriptor& desc) noexcept
    : name_(std::move(name)), desc_(desc) {
    if (desc_.ctrla_address != 0U) {
        ranges_[0] = {desc_.ctrla_address, desc_.ctrla_address};
    }
}

std::span<const AddressRange> Hires::mapped_ranges() const noexcept {
    if (desc_.ctrla_address == 0U) return {};
    return {ranges_.data(), 1U};
}

void Hires::reset() noexcept {
    ctrla_ = 0U;
}

u8 Hires::read(u16 address) noexcept {
    if (desc_.ctrla_address != 0U && address == desc_.ctrla_address) {
        return ctrla_;
    }
    return 0U;
}

void Hires::write(u16 address, u8 value) noexcept {
    if (desc_.ctrla_address != 0U && address == desc_.ctrla_address) {
        ctrla_ = static_cast<u8>(value & (HREN0_MASK | HREN1_MASK | HRPLUS_MASK));
    }
}

u8 Hires::resolution_multiplier(u8 tc_index) const noexcept {
    if (tc_index == 0U && (ctrla_ & HREN0_MASK) != 0U) return 4U;
    if (tc_index == 1U && (ctrla_ & HREN1_MASK) != 0U) return 4U;
    return 1U;
}

} // namespace vioavr::core
