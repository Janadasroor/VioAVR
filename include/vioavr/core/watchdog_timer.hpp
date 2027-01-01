#pragma once

#include "vioavr/core/device.hpp"
#include "vioavr/core/io_peripheral.hpp"
#include <string>
#include <array>

namespace vioavr::core {

class AvrCpu;

class WatchdogTimer final : public IoPeripheral {
public:
    explicit WatchdogTimer(std::string_view name, const WdtDescriptor& desc, AvrCpu& cpu) noexcept;
    ~WatchdogTimer() override;

    [[nodiscard]] std::string_view name() const noexcept override;
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;
    [[nodiscard]] ClockDomain clock_domain() const noexcept override { return ClockDomain::watchdog; }

    void reset() noexcept override;
    void tick(u64 elapsed_cycles) noexcept override;
    [[nodiscard]] bool wants_tick() const noexcept override { return timed_sequence_active_ && timed_sequence_cycles_left_ > 0; }
    [[nodiscard]] u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;
    [[nodiscard]] bool pending_interrupt_request(InterruptRequest& request) const noexcept override;
    [[nodiscard]] bool consume_interrupt_request(InterruptRequest& request) noexcept override;
    [[nodiscard]] bool supports_interrupt_mask() const noexcept override { return true; }

    void reset_watchdog() noexcept;
public:
    void complete_timeout() noexcept;
    void update_interrupt_pending() noexcept;
    void on_event(u64 cycle) noexcept;
    [[nodiscard]] u32 get_timeout_cycles() const noexcept;

private:
    std::string name_;
    WdtDescriptor desc_;
    AvrCpu& cpu_;
    std::array<AddressRange, 1> ranges_;

    u16 wdtcsr_ {};
    u32 cycles_left_ {};
    bool timed_sequence_active_ {false};
    u8 timed_sequence_cycles_left_ {0};
    bool interrupt_pending_ {false};
    bool auto_interrupt_armed_ {false};

};

}  // namespace vioavr::core
