#pragma once
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/types.hpp"
#include <array>
#include <string>

namespace vioavr::core {

struct HiresDescriptor {
    u16 ctrla_address {0U};
};

/// High-Resolution Extension (XMEGA — HIRES for TC0/TC1)
///
/// Models HIRES.CTRLA with HREN[1:0] enabling 4x resolution mode for TC0/TC1
/// and optional HRPLUS bit (XMEGA E).
class Hires final : public IoPeripheral {
public:
    static constexpr u8 HREN0_MASK  = 0x01U;
    static constexpr u8 HREN1_MASK  = 0x02U;
    static constexpr u8 HRPLUS_MASK = 0x04U;

    explicit Hires(std::string name, const HiresDescriptor& desc) noexcept;

    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;
    [[nodiscard]] ClockDomain clock_domain() const noexcept override { return ClockDomain::io; }

    void reset() noexcept override;
    void tick(u64) noexcept override {}
    [[nodiscard]] u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;

    /// Returns 4 when high-resolution mode is enabled for `tc_index` (0 or 1), else 1.
    [[nodiscard]] u8 resolution_multiplier(u8 tc_index) const noexcept;

    [[nodiscard]] bool hrplus_enabled() const noexcept { return (ctrla_ & HRPLUS_MASK) != 0U; }

private:
    std::string name_;
    const HiresDescriptor desc_;
    std::array<AddressRange, 1> ranges_{};
    u8 ctrla_{0U};
};

} // namespace vioavr::core
