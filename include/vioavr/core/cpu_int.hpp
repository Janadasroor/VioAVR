#pragma once
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/device.hpp"
#include <functional>

namespace vioavr::core {

/**
 * @brief Modern Interrupt Controller (AVR8X / megaAVR-0)
 */
class CpuInt : public IoPeripheral {
public:
    explicit CpuInt(const CpuIntDescriptor& desc);

    [[nodiscard]] std::string_view name() const noexcept override { return "CPUINT"; }

    u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;
    void reset() noexcept override;
    void tick(u64) noexcept override {}
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;

    [[nodiscard]] bool is_lvl1_vector(u8 vector_index) const noexcept {
        return lvl1vec_ != 0U && vector_index == lvl1vec_;
    }

    [[nodiscard]] u8 highest_priority_vector() const noexcept {
        if (round_robin_enabled()) {
            u8 next = static_cast<u8>(last_ack_vector_ + 1);
            return (next == 0) ? 1 : next;
        }
        return lvl0pri_;
    }

    void on_interrupt_acknowledged(u8 vector_index) noexcept {
        last_ack_vector_ = vector_index;
    }

    [[nodiscard]] bool is_pmic() const noexcept {
        return desc_.lvl1vec_address == 0U && desc_.ctrla_address == 0x00A2U;
    }

    void on_reti() noexcept override {
        if (is_pmic() && (status_ & 0x04U) != 0) {
            status_ &= ~0x04U;
        } else if ((status_ & 0x02U) != 0) {
            status_ &= ~0x02U;
        } else if ((status_ & 0x01U) != 0) {
            status_ &= ~0x01U;
        }
    }

    [[nodiscard]] u8 lvl0_priority_vector() const noexcept { return lvl0pri_; }
    [[nodiscard]] bool round_robin_enabled() const noexcept { return (ctrla_ & (is_pmic() ? 0x80U : 0x01U)) != 0; }
    [[nodiscard]] bool compact_vector_table() const noexcept { return (ctrla_ & 0x20U) != 0; }
    [[nodiscard]] bool ivsel() const noexcept { return (ctrla_ & 0x40U) != 0; }

    [[nodiscard]] bool is_executing_lvl0() const noexcept { return (status_ & 0x01U) != 0U; }
    [[nodiscard]] bool is_executing_lvl1() const noexcept { return (status_ & 0x02U) != 0U; }
    [[nodiscard]] u8 status() const noexcept { return status_; }

    void set_executing_lvl0(bool active) noexcept {
        if (active) status_ |= 0x01U; else status_ &= ~0x01U;
    }
    void set_executing_lvl1(bool active) noexcept {
        if (active) status_ |= 0x02U; else status_ &= ~0x02U;
    }
    void set_executing_pmic_level(u8 level, bool active) noexcept {
        if (!is_pmic()) return;
        const u8 mask = (level == 3U) ? 0x04U : (level == 2U) ? 0x02U : (level == 1U) ? 0x01U : 0x00U;
        if (active) status_ |= mask; else status_ &= ~mask;
    }

    using CcpCheckCallback = std::function<bool()>;
    void set_ccp_check_callback(CcpCheckCallback cb) noexcept { ccp_check_ = std::move(cb); }

private:
    CpuIntDescriptor desc_;
    u8 ctrla_{0};
    u8 status_{0};
    u8 lvl0pri_{0};
    u8 lvl1vec_{0x00}; // Default to 0x00 (disabled)
    u8 last_ack_vector_{0};
    std::array<AddressRange, 1> ranges_{};
    CcpCheckCallback ccp_check_;
};

} // namespace vioavr::core
