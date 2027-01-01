#include "vioavr/core/lcd_controller.hpp"
#include "vioavr/core/pin_mux.hpp"
#include <algorithm>

namespace vioavr::core {

LcdController::LcdController(std::string_view name, const LcdDescriptor& desc, PinMux& pin_mux) noexcept
    : name_(name), desc_(desc), pin_mux_(pin_mux)
{
    lcddr_.resize(desc_.lcddr_count, 0U);
    
    if (desc_.lcdcra_address != 0U && desc_.lcdccr_address >= desc_.lcdcra_address) {
        ranges_.push_back({desc_.lcdcra_address, desc_.lcdccr_address});
    }
    if (desc_.lcddr_base_address != 0U && desc_.lcddr_count > 0U) {
        ranges_.push_back({desc_.lcddr_base_address, static_cast<u16>(desc_.lcddr_base_address + desc_.lcddr_count - 1U)});
    }
    recalculate_timing();
}

std::string_view LcdController::name() const noexcept { return name_; }

std::span<const AddressRange> LcdController::mapped_ranges() const noexcept
{
    return {ranges_.data(), ranges_.size()};
}

void LcdController::reset() noexcept
{
    lcdcra_ = 0U;
    lcdcrb_ = 0U;
    lcdfrr_ = 0U;
    lcdccr_ = 0U;
    std::fill(lcddr_.begin(), lcddr_.end(), 0U);
    interrupt_pending_ = false;
    set_interrupt_pending(false);
    cycle_accumulator_ = 0U;
    recalculate_timing();
    update_pin_ownership();
}

void LcdController::tick(u64 elapsed_cycles) noexcept
{
    if ((lcdcra_ & kLcden) == 0U) {
        return;
    }

    cycle_accumulator_ += elapsed_cycles;
    
    if (cycle_accumulator_ >= cycles_per_frame_) {
        cycle_accumulator_ %= cycles_per_frame_;
        lcdcra_ |= kLcdif;
        if (lcdcra_ & kLcdie) {
            interrupt_pending_ = true;
            set_interrupt_pending(true);
        }
    }
}

u8 LcdController::read(u16 address) noexcept
{
    if (address == desc_.lcdcra_address) return lcdcra_;
    if (address == desc_.lcdcrb_address) return lcdcrb_;
    if (address == desc_.lcdfrr_address) return lcdfrr_;
    if (address == desc_.lcdccr_address) return lcdccr_;
    
    if (address >= desc_.lcddr_base_address && address < desc_.lcddr_base_address + desc_.lcddr_count) {
        return lcddr_[address - desc_.lcddr_base_address];
    }
    
    return 0U;
}

void LcdController::write(u16 address, u8 value) noexcept
{
    if (address == desc_.lcdcra_address) {
        if (value & kLcdif) {
            lcdcra_ &= static_cast<u8>(~kLcdif);
            interrupt_pending_ = false;
        }
        const u8 old_lcdcra = lcdcra_;
        // Preserve read-only/reserved bits 5 (LCDAB is bit 6 R/W, LCDIF is bit 4 W1C) (LCD-01).
        lcdcra_ = (lcdcra_ & 0x30U) | (value & 0xCFU);
        if ((lcdcra_ & kLcdif) && (lcdcra_ & kLcdie)) {
            interrupt_pending_ = true;
        } else if (!(lcdcra_ & kLcdie)) {
            interrupt_pending_ = false;
        }
        set_interrupt_pending(interrupt_pending_);
        
        if ((old_lcdcra ^ lcdcra_) & kLcden) {
            update_pin_ownership();
        }
    } else if (address == desc_.lcdcrb_address) {
        const u8 old_lcdcrb = lcdcrb_;
        lcdcrb_ = value;
        // LCDPM bits 0-3 (0x0F) and LCDMUX bits 4-5 (0x30) affect ownership
        if ((old_lcdcrb ^ lcdcrb_) & 0x3FU) {
            update_pin_ownership();
        }
        if ((old_lcdcrb ^ lcdcrb_) & 0x80U) { // LCDCS
            recalculate_timing();
        }
        if ((old_lcdcrb ^ lcdcrb_) & kLcdmux) {
            recalculate_timing();
        }
    } else if (address == desc_.lcdfrr_address) {
        lcdfrr_ = value;
        recalculate_timing();
    } else if (address == desc_.lcdccr_address) {
        lcdccr_ = value;
    } else if (address >= desc_.lcddr_base_address && address < desc_.lcddr_base_address + desc_.lcddr_count) {
        lcddr_[address - desc_.lcddr_base_address] = value;
    }
}

bool LcdController::pending_interrupt_request(InterruptRequest& request) const noexcept
{
    if (interrupt_pending_) {
        request = {desc_.vector_index, 0U};
        return true;
    }
    return false;
}

bool LcdController::consume_interrupt_request(InterruptRequest& request) noexcept
{
    if (interrupt_pending_) {
        request = {desc_.vector_index, 0U};
        interrupt_pending_ = false;
        set_interrupt_pending(false);
        lcdcra_ &= static_cast<u8>(~kLcdif);
        return true;
    }
    return false;
}

void LcdController::update_pin_ownership() noexcept
{
    const u8 lcdpm = lcdcrb_ & 0x0FU;
    static constexpr u8 kSegmentLimits[] = {
        13, 15, 17, 19, 21, 23, 24, 25, 27, 29, 31, 33, 35, 37, 39, 40
    };
    if (lcdpm >= sizeof(kSegmentLimits)) return;
    const u8 active_segments = kSegmentLimits[lcdpm];

    // Handle Common pins
    for (u8 i = 0; i < 4; ++i) {
        const auto& pin = desc_.common_pins[i];
        if (pin.port_address != 0U) {
            if (is_enabled()) {
                pin_mux_.claim_pin_by_address(pin.port_address, pin.bit_index, PinOwner::lcd);
            } else {
                pin_mux_.release_pin_by_address(pin.port_address, pin.bit_index, PinOwner::lcd);
            }
        }
    }

    // Handle Segment pins (Up to 40)
    for (u8 i = 0; i < 40; ++i) {
        const auto& pin = desc_.segment_pins[i];
        if (pin.port_address != 0U) {
            if (is_enabled() && i < active_segments) {
                pin_mux_.claim_pin_by_address(pin.port_address, pin.bit_index, PinOwner::lcd);
            } else {
                pin_mux_.release_pin_by_address(pin.port_address, pin.bit_index, PinOwner::lcd);
            }
        }
    }
}

void LcdController::recalculate_timing() noexcept
{
    // Duty multiplier K = 2 * duty (LCDMUX bits 5:4 in LCDCRB) (LCD-02).
    const u8 mux = (lcdcrb_ >> 4) & 0x03U;
    u8 duty = 1;
    switch (mux) {
        case 0: duty = 1; break; // Static
        case 1: duty = 2; break; // 1/2 Duty
        case 2: duty = 3; break; // 1/3 Duty
        case 3: duty = 4; break; // 1/4 Duty
    }
    const u16 K = static_cast<u16>(duty * 2U);

    // Prescaler N (LCDPS bits 6:4 in LCDFRR)
    const u8 ps = (lcdfrr_ >> 4) & 0x07U;
    static constexpr u16 kPrescalers[] = {16, 64, 128, 256, 512, 1024, 2048, 4096};
    const u16 N = kPrescalers[ps];

    // Clock Divider D (LCDCD bits 2:0 in LCDFRR) = LCDCD + 1 (LCD-02).
    const u16 D = static_cast<u16>((lcdfrr_ & 0x07U) + 1U);

    // Frame frequency = f_clk / (N * K * D)
    u64 lcd_cycles = static_cast<u64>(N) * K * D;

    if (lcdcrb_ & 0x80U) { // LCDCS: Asynchronous Clock Select (32.768 kHz)
        cycles_per_frame_ = static_cast<u64>(static_cast<double>(lcd_cycles) * (static_cast<double>(cpu_frequency_) / 32768.0));
    } else {
        cycles_per_frame_ = lcd_cycles;
    }
    if (cycles_per_frame_ == 0U) {
        cycles_per_frame_ = 1U;
    }
}

u8 LcdController::duty_cycle() const noexcept
{
    const u8 mux = (lcdcrb_ >> 4) & 0x03U;
    switch (mux) {
        case 0: return 1; // Static
        case 1: return 2; // 1/2 Duty
        case 2: return 3; // 1/3 Duty
        case 3: return 4; // 1/4 Duty
        default: return 1;
    }
}

u8 LcdController::active_segments() const noexcept
{
    const u8 lcdpm = lcdcrb_ & 0x0FU;
    static constexpr u8 kSegmentLimits[] = {
        13, 15, 17, 19, 21, 23, 24, 25, 27, 29, 31, 33, 35, 37, 39, 40
    };
    if (lcdpm >= sizeof(kSegmentLimits)) return 0;
    return kSegmentLimits[lcdpm];
}

} // namespace vioavr::core
