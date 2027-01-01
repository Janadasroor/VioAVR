#include "vioavr/core/sigrow.hpp"

namespace vioavr::core {

SigRow::SigRow(const SigRowDescriptor& desc) noexcept : desc_(desc) {
    if (desc_.base_address != 0U && desc_.size > 0U) {
        const u32 end = static_cast<u32>(desc_.base_address) + static_cast<u32>(desc_.size) - 1U;
        ranges_[0] = {desc_.base_address, static_cast<u16>(end > 0xFFFFU ? 0xFFFFU : end)};
    }
}

std::span<const AddressRange> SigRow::mapped_ranges() const noexcept {
    if (desc_.base_address == 0U || desc_.size == 0U) return {};
    return {ranges_.data(), 1U};
}

u8 SigRow::read(u16 address) noexcept {
    if (desc_.base_address == 0U || desc_.size == 0U || address < desc_.base_address) return 0U;
    const u16 offset = static_cast<u16>(address - desc_.base_address);
    if (offset >= desc_.size) return 0U;

    if (offset == desc_.tempsense0_offset) return desc_.tempsense0;
    if (offset == desc_.tempsense1_offset) return desc_.tempsense1;

    switch (offset) {
        case OFFSET_DEVICEID0:  return desc_.device_id[0];
        case OFFSET_DEVICEID1:  return desc_.device_id[1];
        case OFFSET_DEVICEID2:  return desc_.device_id[2];
        case OFFSET_OSC16ERR3V: return desc_.osc16err3v;
        case OFFSET_OSC16ERR5V: return desc_.osc16err5v;
        case OFFSET_OSC20ERR3V: return desc_.osc20err3v;
        case OFFSET_OSC20ERR5V: return desc_.osc20err5v;
        default:                return 0xFFU;
    }
}

UserRow::UserRow(const UserRowDescriptor& desc)
    : desc_(desc), bytes_(desc.size, 0xFFU) {
    if (desc_.base_address != 0U && desc_.size > 0U) {
        const u32 end = static_cast<u32>(desc_.base_address) + static_cast<u32>(desc_.size) - 1U;
        ranges_[0] = {desc_.base_address, static_cast<u16>(end > 0xFFFFU ? 0xFFFFU : end)};
    }
}

std::span<const AddressRange> UserRow::mapped_ranges() const noexcept {
    if (desc_.base_address == 0U || desc_.size == 0U) return {};
    return {ranges_.data(), 1U};
}

u8 UserRow::read(u16 address) noexcept {
    if (bytes_.empty() || address < desc_.base_address) return 0U;
    const std::size_t offset = static_cast<std::size_t>(address - desc_.base_address);
    if (offset >= bytes_.size()) return 0U;
    return bytes_[offset];
}

void UserRow::write(u16 address, u8 value) noexcept {
    if (bytes_.empty() || address < desc_.base_address) return;
    const std::size_t offset = static_cast<std::size_t>(address - desc_.base_address);
    if (offset >= bytes_.size()) return;
    bytes_[offset] = value;
}

} // namespace vioavr::core
