#pragma once
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/types.hpp"
#include <array>
#include <string>

namespace vioavr::core {

struct WexDescriptor {
    u16 ctrl_address {0U};
    u16 dtboth_address {0U};
    u16 dtls_address {0U};
    u16 dths_address {0U};
    u16 dtbothbuf_address {0U};
    u16 dtlsbuf_address {0U};
    u16 dthsbuf_address {0U};
    u16 outovdis_address {0U};
    u16 pgm_address {0U};
    u16 pgv_address {0U};
    u16 pgvbuf_address {0U};
    u16 status_address {0U};
    u16 faultctrl_address {0U};
};

/// Waveform Extension (AVR-Ex — WEX for TCE0)
///
/// Supports dead-time insertion (DTBOTH/DTLS/DTHS + buffered variants),
/// output override disable (OUTOVDIS), pattern generation (PGM/PGV/PGVBUF),
/// status flags (FAULT, DTLSBUFV, DTHSBUFV, PGVBUFV), and fault shutoff.
class Wex final : public IoPeripheral {
public:
    static constexpr u8 STATUS_FAULT_MASK    = 0x01U;
    static constexpr u8 STATUS_DTLSBUFV_MASK = 0x02U;
    static constexpr u8 STATUS_DTHSBUFV_MASK = 0x04U;
    static constexpr u8 STATUS_PGVBUFV_MASK  = 0x08U;

    explicit Wex(std::string name, const WexDescriptor& desc) noexcept;

    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;
    [[nodiscard]] ClockDomain clock_domain() const noexcept override { return ClockDomain::io; }

    void reset() noexcept override;
    void tick(u64 elapsed_cycles) noexcept override;
    [[nodiscard]] u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;

    /// Called by companion TCE0 on UPDATE event to latch buffered dead-time and PGV values.
    void on_update() noexcept;

    /// Notify WEX of a raw TCE0 WO transition so dead-time blanking can be armed.
    void set_wo_level(u8 channel, bool raw_wo) noexcept;

    /// Trigger or clear a hardware fault condition (latches STATUS.FAULT).
    void trigger_fault(bool active = true) noexcept;

    /// Compute the WEX output level for `channel` given raw TCE0 waveform output `raw_wo`.
    /// Priority: fault shutoff > pattern generation override > dead-time blanking > raw_wo.
    [[nodiscard]] bool get_output_level(u8 channel, bool raw_wo) const noexcept;

    [[nodiscard]] u8 dt_both() const noexcept { return dtboth_; }
    [[nodiscard]] u8 dt_ls() const noexcept { return dtls_; }
    [[nodiscard]] u8 dt_hs() const noexcept { return dths_; }
    [[nodiscard]] u8 pgm() const noexcept { return pgm_; }
    [[nodiscard]] u8 pgv() const noexcept { return pgv_; }
    [[nodiscard]] u8 outovdis() const noexcept { return outovdis_; }
    [[nodiscard]] u8 status() const noexcept { return status_; }
    [[nodiscard]] u8 faultctrl() const noexcept { return faultctrl_; }
    [[nodiscard]] bool fault_active() const noexcept { return fault_active_ || ((status_ & STATUS_FAULT_MASK) != 0U); }

private:
    [[nodiscard]] bool dt_enabled_for_channel(u8 channel) const noexcept;

    std::string name_;
    const WexDescriptor desc_;
    std::array<AddressRange, 13> ranges_{};

    u8 ctrl_{0U};
    u8 dtboth_{0U};
    u8 dtls_{0U};
    u8 dths_{0U};
    u8 dtbothbuf_{0U};
    u8 dtlsbuf_{0U};
    u8 dthsbuf_{0U};
    u8 outovdis_{0U};
    u8 pgm_{0U};
    u8 pgv_{0U};
    u8 pgvbuf_{0U};
    u8 status_{0U};
    u8 faultctrl_{0U};

    bool fault_active_{false};
    u8 last_wo_levels_{0U};
    std::array<bool, 4> dt_pending_{};
    std::array<u16, 4> dt_counters_{};
};

} // namespace vioavr::core
