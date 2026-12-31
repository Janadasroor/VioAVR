#include "vioavr/core/wdt8x.hpp"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/cpu_control.hpp"

namespace vioavr::core {

Wdt8x::Wdt8x(const Wdt8xDescriptor& descriptor, AvrCpu& cpu) noexcept
    : desc_(descriptor), cpu_(cpu)
{
    u16 max_addr = desc_.ctrla_address;
    if (desc_.winctrla_address > max_addr) max_addr = desc_.winctrla_address;
    if (desc_.intctrl_address > max_addr) max_addr = desc_.intctrl_address;
    if (desc_.status_address > max_addr) max_addr = desc_.status_address;
    
    ranges_[0] = AddressRange{desc_.ctrla_address, max_addr};
}

std::span<const AddressRange> Wdt8x::mapped_ranges() const noexcept {
    return ranges_;
}

void Wdt8x::reset() noexcept {
    ctrla_ = 0x00U;
    winctrla_ = 0x00U;
    intctrl_ = 0x00U;
    status_ = 0x00U;
    enabled_ = false;
    elapsed_cycles_ = 0;
    update_interrupt_pending();
}

void Wdt8x::restore_config_after_wdt_reset(u8 ctrla, u8 winctrla) noexcept {
    ctrla_ = ctrla;
    winctrla_ = winctrla;
    elapsed_cycles_ = 0;
    update_timeout();
}

void Wdt8x::update_interrupt_pending() noexcept {
    set_interrupt_pending((intctrl_ & INTCTRL_EWIE) != 0U && (status_ & STATUS_EWIF) != 0U);
}

void Wdt8x::tick(u64 elapsed_cycles) noexcept {
    if (!enabled_) return;

    u64 prev_elapsed = elapsed_cycles_;
    elapsed_cycles_ += elapsed_cycles;

    // Check Early Warning
    // Simplification: EW occurs at 50% of the timeout for now.
    if (prev_elapsed < (timeout_cycles_ / 2) && elapsed_cycles_ >= (timeout_cycles_ / 2)) {
        status_ |= STATUS_EWIF;
        update_interrupt_pending();
    }

    if (elapsed_cycles_ >= timeout_cycles_) {
        cpu_.reset(ResetCause::watchdog);
        // Don't call reset() here — cpu_.reset() triggers system reset which calls Wdt8x::reset().
        // Calling it again would zero configuration registers (CTRLA, WINCTRLA) which persist
        // across Watchdog Reset on real hardware.
    }
}

u8 Wdt8x::read(u16 address) noexcept {
    if (address == desc_.ctrla_address) return ctrla_;
    if (address == desc_.winctrla_address) return winctrla_;
    if (address == desc_.intctrl_address) return intctrl_;
    if (address == desc_.status_address) return status_;
    return 0U;
}

void Wdt8x::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        if ((status_ & STATUS_LOCK) == 0U && cpu_.cpu_control().is_ccp_unlocked()) {
            ctrla_ = value;
            update_timeout();
        }
    }
    else if (address == desc_.winctrla_address) {
        if ((status_ & STATUS_LOCK) == 0U && cpu_.cpu_control().is_ccp_unlocked()) {
            winctrla_ = value;
            update_timeout();
        }
    }
    else if (address == desc_.intctrl_address) {
        intctrl_ = value;
        update_interrupt_pending();
    }
    else if (address == desc_.status_address) {
        // Clear EWIF by writing 1
        if (value & STATUS_EWIF) status_ &= ~STATUS_EWIF;
        // LOCK bit (bit 7) is CCP-protected, write-1-only (cleared only by reset)
        if ((value & STATUS_LOCK) != 0U && cpu_.cpu_control().is_ccp_unlocked()) {
            status_ |= STATUS_LOCK;
        }
        update_interrupt_pending();
    }
}

void Wdt8x::reset_timer() noexcept {
    u8 window = (desc_.winctrla_address != 0) ? (winctrla_ & 0x0FU) : ((ctrla_ >> 4U) & 0x0FU);

    // Window mode check
    if (enabled_ && window != 0) {
        if (elapsed_cycles_ < window_cycles_) {
            // "WDR executed before the open window period" -> Immediate Reset
            // Don't call reset() directly; cpu_.reset() triggers system reset if connected.
            cpu_.reset(ResetCause::watchdog);
            elapsed_cycles_ = 0;
            return;
        }
        // In window mode, a valid WDR within the open window is expected
        elapsed_cycles_ = 0;
        return;
    }

    if (!enabled_) {
        u8 period = ctrla_ & 0x0FU;
        if (period == 0U || period > 11U) {
            // Period 0 means WDT is off; >11 is reserved in AVR8X.
            return;
        }
        enabled_ = true;
        const u64 freq = cpu_.cycles_per_second();
        timeout_cycles_ = freq * (1ULL << (period - 1U)) / 125ULL;
    }
    elapsed_cycles_ = 0;
}

bool Wdt8x::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if ((intctrl_ & INTCTRL_EWIE) && (status_ & STATUS_EWIF)) {
        request.vector_index = desc_.vector_index;
        return true;
    }
    return false;
}

bool Wdt8x::consume_interrupt_request(InterruptRequest& request) noexcept {
    if (pending_interrupt_request(request)) {
        // EWIF is NOT cleared by hardware vectoring in AVR8X (software W1C required)
        return true;
    }
    return false;
}

void Wdt8x::update_timeout() noexcept {
    u8 period = ctrla_ & 0x0FU;
    u8 window = 0;

    if (desc_.winctrla_address != 0) {
        window = winctrla_ & 0x0FU;
    } else {
        // Window bits are 7:4 of CTRLA in Mega-0 series
        window = (ctrla_ >> 4U) & 0x0FU;
    }

    if (period == 0U || period > 11U) {
        enabled_ = false;
        return;
    }
    
    enabled_ = true;
    // Base frequency is approx 32kHz WDTOSC.
    // period bits: 0=OFF, 1=8ms, 2=16ms, 3=32ms, 4=64ms, ... 11=8s
    // Scale CPU cycles with actual frequency: 8ms = cpu_freq_hz / 125 cycles.
    const u64 freq = cpu_.cycles_per_second();
    timeout_cycles_ = freq * (1ULL << (period - 1U)) / 125ULL;
    
    if (window != 0U && window <= 11U) {
        // Window cycles are same mapping but for the CLOSED period.
        window_cycles_ = freq * (1ULL << (window - 1U)) / 125ULL;
    } else {
        window_cycles_ = 0;
    }
}

} // namespace vioavr::core
