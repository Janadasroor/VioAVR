#pragma once

#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/device.hpp"
#include <cmath>
#include <string>
#include <vector>

namespace vioavr::core {
class PinMux;

/**
 * @brief Liquid Crystal Display (LCD) Controller
 * 
 * Supports driving external LCD glass with multiple common and segment lines.
 * Found in devices like ATmega169.
 */
class LcdController final : public IoPeripheral {
public:
    LcdController(std::string_view name, const LcdDescriptor& desc, PinMux& pin_mux) noexcept;

    [[nodiscard]] std::string_view name() const noexcept override;
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;

    void reset() noexcept override;
    void tick(u64 elapsed_cycles) noexcept override;

    [[nodiscard]] u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;

    [[nodiscard]] bool pending_interrupt_request(InterruptRequest& request) const noexcept override;
    bool consume_interrupt_request(InterruptRequest& request) noexcept override;
    
    // Bridge Access
    [[nodiscard]] const std::vector<u8>& display_data() const noexcept { return lcddr_; }
    [[nodiscard]] u8 duty_cycle() const noexcept; // Returns 1, 2, 3, or 4
    [[nodiscard]] u8 active_segments() const noexcept;
    [[nodiscard]] bool is_enabled() const noexcept { return (lcdcra_ & kLcden) != 0; }
    
    void set_frequency(double hz) noexcept {
        if (!std::isfinite(hz) || hz <= 0.0) return;
        cpu_frequency_ = hz;
        recalculate_timing();
    }

private:
    void update_pin_ownership() noexcept;
    void recalculate_timing() noexcept;

    std::string name_;
    LcdDescriptor desc_;
    PinMux& pin_mux_;
    std::vector<AddressRange> ranges_;

    u8 lcdcra_ {0U};
    u8 lcdcrb_ {0U};
    u8 lcdfrr_ {0U};
    u8 lcdccr_ {0U};
    std::vector<u8> lcddr_;

    bool interrupt_pending_ {false};
    u64 cycle_accumulator_ {0U};
    u64 cycles_per_frame_ {256000U};
    double cpu_frequency_ {16000000.0};
    
    // LCD Control bits (ATmega169 values)
    static constexpr u8 kLcden  = 0x80U;
    static constexpr u8 kLcdab  = 0x40U;
    static constexpr u8 kLcdif  = 0x10U;
    static constexpr u8 kLcdie  = 0x08U;
    static constexpr u8 kLcdmux = 0x30U;
};

} // namespace vioavr::core
