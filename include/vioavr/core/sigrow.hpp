#pragma once
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/types.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace vioavr::core {

struct SigRowDescriptor {
    u16 base_address {0x1100U};
    u16 size {0x28U};
    std::array<u8, 3> device_id {0U, 0U, 0U};
    u8 tempsense0 {0U};
    u8 tempsense1 {0U};
    u8 osc16err3v {0U};
    u8 osc16err5v {0U};
    u8 osc20err3v {0U};
    u8 osc20err5v {0U};
    u16 tempsense0_offset {0x20U};
    u16 tempsense1_offset {0x21U};
};

/// Signature Row (SIGROW) — read-only factory device ID and calibration bytes.
class SigRow final : public IoPeripheral {
public:
    static constexpr u16 OFFSET_DEVICEID0  = 0x00U;
    static constexpr u16 OFFSET_DEVICEID1  = 0x01U;
    static constexpr u16 OFFSET_DEVICEID2  = 0x02U;
    static constexpr u16 OFFSET_TEMPSENSE0 = 0x20U;
    static constexpr u16 OFFSET_TEMPSENSE1 = 0x21U;
    static constexpr u16 OFFSET_OSC16ERR3V = 0x22U;
    static constexpr u16 OFFSET_OSC16ERR5V = 0x23U;
    static constexpr u16 OFFSET_OSC20ERR3V = 0x24U;
    static constexpr u16 OFFSET_OSC20ERR5V = 0x25U;

    explicit SigRow(const SigRowDescriptor& desc) noexcept;

    [[nodiscard]] std::string_view name() const noexcept override { return "SIGROW"; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;
    [[nodiscard]] ClockDomain clock_domain() const noexcept override { return ClockDomain::io; }

    void reset() noexcept override {} // Factory bytes are preserved across reset
    void tick(u64) noexcept override {}
    [[nodiscard]] u8 read(u16 address) noexcept override;
    void write(u16, u8) noexcept override {} // Strictly read-only

private:
    const SigRowDescriptor desc_;
    std::array<AddressRange, 1> ranges_{};
};

struct UserRowDescriptor {
    u16 base_address {0x1300U};
    u16 size {64U};
};

/// User Row (USERROW) — read/write non-volatile byte array preserved across reset.
class UserRow final : public IoPeripheral {
public:
    explicit UserRow(const UserRowDescriptor& desc);

    [[nodiscard]] std::string_view name() const noexcept override { return "USERROW"; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;
    [[nodiscard]] ClockDomain clock_domain() const noexcept override { return ClockDomain::io; }

    void reset() noexcept override {} // Non-volatile: preserved across reset
    void tick(u64) noexcept override {}
    [[nodiscard]] u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;

    [[nodiscard]] const std::vector<u8>& data() const noexcept { return bytes_; }
    [[nodiscard]] std::size_t size() const noexcept { return bytes_.size(); }

private:
    const UserRowDescriptor desc_;
    std::array<AddressRange, 1> ranges_{};
    std::vector<u8> bytes_;
};

} // namespace vioavr::core
