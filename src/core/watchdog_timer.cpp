#include "vioavr/core/watchdog_timer.hpp"
#include "vioavr/core/avr_cpu.hpp"
#include <algorithm>

namespace vioavr::core {
    
static void watchdog_callback(u64 cycle, void* param) {
    static_cast<WatchdogTimer*>(param)->on_event(cycle);
}

static void wdce_expiry_callback(u64 /*cycle*/, void* param) {
    static_cast<WatchdogTimer*>(param)->tick(4U);
}

namespace {
constexpr u8 kWdif = 0x80U;
constexpr u8 kWdie = 0x40U;
constexpr u8 kWdp3 = 0x20U;
constexpr u8 kWdce = 0x10U;
constexpr u8 kWde  = 0x08U;
constexpr u8 kWdpMask = 0x07U;

// Watchdog timeout is approximately based on a 128kHz oscillator.
// We'll assume a 16MHz CPU for cycle calculations: 125 CPU cycles per WDT cycle.
constexpr u32 kCpuCyclesPerWdtCycle = 125U;

const u32 kWdtTicks[] = {
    2048U,    // 0: 16ms
    4096U,    // 1: 32ms
    8192U,    // 2: 64ms
    16384U,   // 3: 0.125s
    32768U,   // 4: 0.25s
    65536U,   // 5: 0.5s
    131072U,  // 6: 1.0s
    262144U,  // 7: 2.0s
    524288U,  // 8: 4.0s
    1048576U  // 9: 8.0s
};
}

WatchdogTimer::WatchdogTimer(std::string_view name, const WdtDescriptor& desc, AvrCpu& cpu) noexcept
    : name_(name), desc_(desc), cpu_(cpu), ranges_{{{desc_.wdtcsr_address, desc_.wdtcsr_address}}}
{
}

WatchdogTimer::~WatchdogTimer()
{
    cpu_.bus().scheduler().cancel(watchdog_callback, this);
    cpu_.bus().scheduler().cancel(wdce_expiry_callback, this);
}

std::string_view WatchdogTimer::name() const noexcept
{
    return name_;
}

std::span<const AddressRange> WatchdogTimer::mapped_ranges() const noexcept
{
    return ranges_;
}

void WatchdogTimer::reset() noexcept
{
    cpu_.bus().scheduler().cancel(watchdog_callback, this);
    cpu_.bus().scheduler().cancel(wdce_expiry_callback, this);
    wdtcsr_ = 0U;
    cycles_left_ = 0U;
    timed_sequence_active_ = false;
    timed_sequence_cycles_left_ = 0;
    interrupt_pending_ = false;
    auto_interrupt_armed_ = false;
    update_interrupt_pending();
}

void WatchdogTimer::tick(const u64 elapsed_cycles) noexcept
{
    if (timed_sequence_active_) {
        if (elapsed_cycles >= timed_sequence_cycles_left_) {
            timed_sequence_active_ = false;
            timed_sequence_cycles_left_ = 0;
            wdtcsr_ &= static_cast<u8>(~kWdce);
            cpu_.bus().scheduler().cancel(wdce_expiry_callback, this);
        } else {
            timed_sequence_cycles_left_ -= static_cast<u8>(elapsed_cycles);
        }
    }
}

void WatchdogTimer::on_event(u64 cycle) noexcept {
    (void)cycle;
    complete_timeout();
}

u8 WatchdogTimer::read(const u16 address) noexcept
{
    if (address == desc_.wdtcsr_address) {
        u8 val = static_cast<u8>((wdtcsr_ & 0x7FU) | (interrupt_pending_ ? kWdif : 0U));
        if ((cpu_.cpu_control().mcusr() & MCUSR_WDRF) != 0U) {
            val |= desc_.wde_mask;
        }
        return val;
    }
    return 0U;
}

void WatchdogTimer::write(const u16 address, const u8 value) noexcept
{
    if (address == desc_.wdtcsr_address) {
        // Timed sequence start: WDCE and WDE must be set to 1
        if ((value & kWdce) != 0U && (value & desc_.wde_mask) != 0U) {
            timed_sequence_active_ = true;
            timed_sequence_cycles_left_ = 4; // 4-cycle timed change window per AVR datasheet
            wdtcsr_ |= kWdce;
            cpu_.bus().scheduler().cancel(wdce_expiry_callback, this);
            cpu_.bus().scheduler().schedule(4U, wdce_expiry_callback, this);
            return;
        }

        if (timed_sequence_active_) {
            // Honor WDIF write-1-to-clear even inside a timed write
            if (value & kWdif) {
                interrupt_pending_ = false;
                auto_interrupt_armed_ = false;
            }
            // Update WDE, WDIE, and WDP bits; WDCE and WDIF are not stored in wdtcsr_
            u8 new_wdtcsr = static_cast<u8>(value & static_cast<u8>(~(kWdce | kWdif)));
            // Datasheet: WDE is overridden by MCUSR.WDRF and cannot be cleared while WDRF=1
            if ((cpu_.cpu_control().mcusr() & MCUSR_WDRF) != 0U) {
                new_wdtcsr |= desc_.wde_mask;
            }
            wdtcsr_ = new_wdtcsr;
            timed_sequence_active_ = false;
            timed_sequence_cycles_left_ = 0;
            cpu_.bus().scheduler().cancel(wdce_expiry_callback, this);
            reset_watchdog();
        } else {
            // Safety level 1/2 quirks:
            // - WDIE can be changed anytime
            // - WDE can be SET anytime, but CLEARED only via timed sequence
            const u8 prev = static_cast<u8>(wdtcsr_);
            u8 new_wdtcsr = prev;

            // Allow changing WDIE
            if (value & desc_.wdie_mask) new_wdtcsr |= desc_.wdie_mask;
            else new_wdtcsr &= static_cast<u8>(~desc_.wdie_mask);

            // Allow setting WDE
            if (value & desc_.wde_mask) new_wdtcsr |= desc_.wde_mask;

            // WDE override while MCUSR.WDRF is set
            if ((cpu_.cpu_control().mcusr() & MCUSR_WDRF) != 0U) {
                new_wdtcsr |= desc_.wde_mask;
            }

            // Allow clearing WDIF by writing 1
            if (value & kWdif) {
                interrupt_pending_ = false;
                auto_interrupt_armed_ = false;
            }

            wdtcsr_ = new_wdtcsr;
            const bool was_active = (prev & (desc_.wde_mask | desc_.wdie_mask)) != 0U;
            const bool is_active = (wdtcsr_ & (desc_.wde_mask | desc_.wdie_mask)) != 0U;
            if (was_active != is_active) {
                reset_watchdog();
            }
        }
    }
    update_interrupt_pending();
}

bool WatchdogTimer::pending_interrupt_request(InterruptRequest& request) const noexcept
{
    if (interrupt_pending_ && ((wdtcsr_ & desc_.wdie_mask) != 0U || auto_interrupt_armed_)) {
        request = {desc_.vector_index, 0U};
        return true;
    }
    return false;
}

bool WatchdogTimer::consume_interrupt_request(InterruptRequest& request) noexcept
{
    if (pending_interrupt_request(request)) {
        interrupt_pending_ = false;
        auto_interrupt_armed_ = false;
        if (wdtcsr_ & desc_.wde_mask) {
            wdtcsr_ &= static_cast<u8>(~desc_.wdie_mask);
        }
        update_interrupt_pending();
        return true;
    }
    return false;
}

void WatchdogTimer::reset_watchdog() noexcept
{
    cpu_.bus().scheduler().cancel(watchdog_callback, this);
    
    if ((wdtcsr_ & (desc_.wde_mask | desc_.wdie_mask)) == 0U) return;
    
    cycles_left_ = get_timeout_cycles();
    cpu_.bus().scheduler().schedule(cycles_left_, watchdog_callback, this);
}

void WatchdogTimer::complete_timeout() noexcept
{
    if (wdtcsr_ & desc_.wdie_mask) {
        interrupt_pending_ = true;
        // ATmega datasheet: in Interrupt and System Reset mode (WDIE=1, WDE=1),
        // WDIE is automatically cleared on the first timeout so the next timeout resets,
        // while the first timeout's interrupt request still fires once.
        if (wdtcsr_ & desc_.wde_mask) {
            wdtcsr_ &= static_cast<u8>(~desc_.wdie_mask);
            auto_interrupt_armed_ = true;
        }
        update_interrupt_pending();
    } else if (wdtcsr_ & desc_.wde_mask) {
        cpu_.reset(ResetCause::watchdog);
    }
    
    if (wdtcsr_ & (desc_.wde_mask | desc_.wdie_mask)) {
        reset_watchdog();
    }
}

void WatchdogTimer::update_interrupt_pending() noexcept {
    InterruptRequest req;
    set_interrupt_pending(pending_interrupt_request(req));
}

u32 WatchdogTimer::get_timeout_cycles() const noexcept
{
    u8 p = static_cast<u8>(((wdtcsr_ & kWdp3) >> 2U) | (wdtcsr_ & kWdpMask));
    if (p > 9U) p = 9U;
    const u64 cpu_hz = cpu_.cycles_per_second();
    const u64 total = (static_cast<u64>(kWdtTicks[p]) * cpu_hz) / 128000ULL;
    return static_cast<u32>(std::min<u64>(std::max<u64>(total, 1ULL), 0xFFFFFFFFULL));
}

}  // namespace vioavr::core
