#pragma once

#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/device.hpp"
#include <string>
#include <array>

namespace vioavr::core {

class AvrCpu;

class Wdt8x : public IoPeripheral {
public:
    Wdt8x(const Wdt8xDescriptor& descriptor, AvrCpu& cpu) noexcept;
    virtual ~Wdt8x() override = default;

    virtual std::string_view name() const noexcept override { return "WDT8X"; }
    virtual std::span<const AddressRange> mapped_ranges() const noexcept override;
    virtual ClockDomain clock_domain() const noexcept override { return ClockDomain::watchdog; }

    virtual void reset() noexcept override;
    virtual void tick(u64 elapsed_cycles) noexcept override;
    virtual u8 read(u16 address) noexcept override;
    virtual void write(u16 address, u8 value) noexcept override;
    virtual bool pending_interrupt_request(InterruptRequest& request) const noexcept override;
    virtual bool consume_interrupt_request(InterruptRequest& request) noexcept override;
    [[nodiscard]] bool supports_interrupt_mask() const noexcept override { return true; }
    
    // External Interface
    void reset_timer() noexcept;
    [[nodiscard]] u8 ctrla() const noexcept { return ctrla_; }
    [[nodiscard]] u8 winctrla() const noexcept { return winctrla_; }
    void restore_config_after_wdt_reset(u8 ctrla, u8 winctrla) noexcept;

private:
    const Wdt8xDescriptor desc_;
    AvrCpu& cpu_;
    std::array<AddressRange, 1> ranges_{};

    u8 ctrla_{0};
    u8 winctrla_{0};
    u8 intctrl_{0};
    u8 status_{0};

    bool enabled_{false};
    u64 timeout_cycles_{0};
    u64 window_cycles_{0};
    u64 elapsed_cycles_{0};
    
    // Status/Interrupt bits
    static constexpr u8 INTCTRL_EWIE = 0x01U;
    static constexpr u8 STATUS_EWIF = 0x01U;
    static constexpr u8 STATUS_WINBUSY = 0x04U;
    static constexpr u8 STATUS_CTRLBUSY = 0x02U;
    static constexpr u8 STATUS_LOCK = 0x80U;
    
    void update_timeout() noexcept;
    void update_interrupt_pending() noexcept;
};

} // namespace vioavr::core
