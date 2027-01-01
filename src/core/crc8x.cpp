#include "vioavr/core/crc8x.hpp"

namespace vioavr::core {

Crc8x::Crc8x(const Crc8xDescriptor& descriptor, std::span<const u16> flash) noexcept
    : desc_(descriptor), flash_(flash)
{
    u16 end = desc_.ctrla_address;
    if (desc_.ctrlb_address > end) end = desc_.ctrlb_address;
    if (desc_.status_address > end) end = desc_.status_address;
    if (desc_.data_address > end) end = desc_.data_address;
    if (desc_.checksum_address != 0U) {
        u16 cs_end = static_cast<u16>(desc_.checksum_address + 3U);
        if (cs_end > end) end = cs_end;
    }
    
    if (desc_.ctrla_address != 0U) {
        ranges_[0] = AddressRange{desc_.ctrla_address, end};
    }
}

std::span<const AddressRange> Crc8x::mapped_ranges() const noexcept {
    if (desc_.ctrla_address == 0U) return {};
    return ranges_;
}

void Crc8x::reset_checksum_seed() noexcept {
    checksum_ = is_crc32() ? 0xFFFFFFFFU : 0xFFFFU;
}

void Crc8x::reset() noexcept {
    ctrla_ = 0;
    ctrlb_ = 0;
    status_ = 0;
    data_ = 0;
    checksum_ = 0xFFFFU;
    busy_ = false;
    remaining_cycles_ = 0;
}

void Crc8x::tick(u64 elapsed_cycles) noexcept {
    if (!busy_) return;

    if (elapsed_cycles >= remaining_cycles_) {
        busy_ = false;
        remaining_cycles_ = 0;
        status_ &= ~0x01U; // Clear BUSY
        // OK flag (bit 1) set when residual checksum matches expected value (0 for CRC-16, 0 or 0xDEBB20E3 for CRC-32).
        const bool ok = (checksum_ == 0U) || (is_crc32() && checksum_ == 0xDEBB20E3U);
        if (ok) {
            status_ |= 0x02U;
        } else {
            status_ &= ~0x02U;
        }
    } else {
        remaining_cycles_ -= elapsed_cycles;
    }
}

u8 Crc8x::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (desc_.ctrlb_address != 0 && address == desc_.ctrlb_address) return ctrlb_;
    if (address == desc_.status_address) return status_;
    if (desc_.data_address != 0 && address == desc_.data_address) return data_;
    if (desc_.checksum_address != 0) {
        if (address == desc_.checksum_address) return static_cast<u8>(checksum_ & 0xFFU);
        if (address == desc_.checksum_address + 1U) return static_cast<u8>((checksum_ >> 8U) & 0xFFU);
        if (address == desc_.checksum_address + 2U) return static_cast<u8>((checksum_ >> 16U) & 0xFFU);
        if (address == desc_.checksum_address + 3U) return static_cast<u8>((checksum_ >> 24U) & 0xFFU);
    }
    return 0;
}

void Crc8x::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        if (value & 0x80U) {
            // CTRLA.RESET (bit 7) resets accumulator, status, and active scan (CRC-03).
            busy_ = false;
            remaining_cycles_ = 0;
            status_ = 0;
            ctrla_ = value & 0x03U;
            reset_checksum_seed();
            return;
        }
        ctrla_ = value & 0x03U; // ENABLE(0), NMIEN(1)
        if (value & 0x01U) {
            start_scan();
        }
    } else if (desc_.ctrlb_address != 0 && address == desc_.ctrlb_address) {
        const u8 old_mode = static_cast<u8>((ctrlb_ >> 4U) & 0x03U);
        ctrlb_ = value & 0x33U; // SRC(0-1), MODE(4-5)
        if (((ctrlb_ >> 4U) & 0x03U) != old_mode) {
            busy_ = false;
            remaining_cycles_ = 0U;
            reset_checksum_seed();
        }
    } else if (desc_.data_address != 0 && address == desc_.data_address) {
        data_ = value;
        feed_byte(value); // Streaming DATA feed into accumulator (CRC-01).
    }
}

void Crc8x::feed_byte(u8 byte) noexcept {
    if (is_crc32()) {
        // IEEE 802.3 CRC-32 (reflected polynomial 0xEDB88320)
        checksum_ ^= byte;
        for (int i = 0; i < 8; ++i) {
            if (checksum_ & 1U) checksum_ = (checksum_ >> 1U) ^ 0xEDB88320U;
            else checksum_ >>= 1U;
        }
    } else {
        // CRC-16-CCITT (polynomial 0x1021)
        u16 crc = static_cast<u16>(checksum_ & 0xFFFFU);
        crc ^= static_cast<u16>(byte) << 8U;
        for (int i = 0; i < 8; ++i) {
            if (crc & 0x8000U) crc = static_cast<u16>((crc << 1U) ^ 0x1021U);
            else crc = static_cast<u16>(crc << 1U);
        }
        checksum_ = crc;
    }
}

void Crc8x::start_scan() noexcept {
    busy_ = true;
    status_ |= 0x01U; // BUSY
    status_ &= ~0x02U; // Clear OK

    const u8 src = ctrlb_ & 0x03U;
    std::span<const u16> scan_data = flash_;
    if (src == 0x01U && flash_.size() > 1U) {
        // Boot section (first quarter of flash as fallback when fuse size is unavailable)
        scan_data = flash_.subspan(0, flash_.size() / 4U);
    } else if (src == 0x02U && flash_.size() > 1U) {
        // Application section (upper three quarters)
        const size_t offset = flash_.size() / 4U;
        scan_data = flash_.subspan(offset, flash_.size() - offset);
    }
    checksum_ = calculate_crc(scan_data);

    // Scan takes time proportional to flash size
    remaining_cycles_ = scan_data.size();
}

u32 Crc8x::calculate_crc(std::span<const u16> data) const noexcept {
    if (is_crc32()) {
        u32 crc = 0xFFFFFFFFU;
        for (u16 word : data) {
            u8 bytes[2] = {static_cast<u8>(word & 0xFFU), static_cast<u8>((word >> 8U) & 0xFFU)};
            for (u8 b : bytes) {
                crc ^= b;
                for (int i = 0; i < 8; ++i) {
                    if (crc & 1U) crc = (crc >> 1U) ^ 0xEDB88320U;
                    else crc >>= 1U;
                }
            }
        }
        return crc;
    }
    u16 crc = 0xFFFFU;
    for (u16 word : data) {
        // Process Low Byte
        u8 lb = static_cast<u8>(word & 0xFFU);
        crc ^= static_cast<u16>(lb) << 8U;
        for (int i = 0; i < 8; ++i) {
            if (crc & 0x8000U) crc = static_cast<u16>((crc << 1U) ^ 0x1021U);
            else crc = static_cast<u16>(crc << 1U);
        }
        // Process High Byte
        u8 hb = static_cast<u8>(word >> 8U);
        crc ^= static_cast<u16>(hb) << 8U;
        for (int i = 0; i < 8; ++i) {
            if (crc & 0x8000U) crc = static_cast<u16>((crc << 1U) ^ 0x1021U);
            else crc = static_cast<u16>(crc << 1U);
        }
    }
    return crc;
}
    
void Crc8x::set_event_system(EventSystem* evsys) noexcept {
    evsys_ = evsys;
}

} // namespace vioavr::core
