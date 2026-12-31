#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/memory_bus.hpp"
#include <stdexcept>
#include <cstdio>
#include <cmath>

namespace vioavr::core {

PinMux::PinMux(u8 num_ports) noexcept
{
    (void)num_ports;
    u8 actual_ports = 16;
    ports_.resize(actual_ports);
    for (auto& port : ports_) {
        port.resize(8); // Standard AVR ports have 8 pins
        for (auto& pin : port) {
            pin.active_claims = (1U << static_cast<u8>(PinOwner::gpio));
        }
    }
}

void PinMux::register_port(u16 pin_address, u8 port_idx) noexcept
{
    addr_to_port_[pin_address] = port_idx;
}

bool PinMux::claim_pin(u8 port_idx, u8 bit_idx, PinOwner owner) noexcept
{
    if (port_idx >= ports_.size() || bit_idx >= 8) return false;

    auto& entry = ports_[port_idx][bit_idx];
    const u32 claim_bit = (1U << static_cast<u8>(owner));

    if (!(entry.active_claims & claim_bit)) {
        Logger::debug("PinMux::claim_pin port=" + std::to_string(port_idx) + " bit=" + std::to_string(bit_idx) + " owner=" + std::to_string(static_cast<int>(owner)));
        entry.active_claims |= claim_bit;
        reevaluate_ownership(port_idx, bit_idx);
    }
    
    return true;
}

bool PinMux::claim_pin_by_address(u16 pin_address, u8 bit_index, PinOwner owner) noexcept
{
    auto it = addr_to_port_.find(pin_address);
    if (it == addr_to_port_.end()) return false;
    return claim_pin(it->second, bit_index, owner);
}

void PinMux::release_pin(u8 port_idx, u8 bit_idx, PinOwner owner) noexcept
{
    if (port_idx >= ports_.size() || bit_idx >= 8) return;
    if (owner == PinOwner::gpio) return; // Cannot release GPIO

    auto& entry = ports_[port_idx][bit_idx];
    const u32 claim_bit = (1U << static_cast<u8>(owner));

    if (entry.active_claims & claim_bit) {
        entry.active_claims &= ~claim_bit;
        entry.drive_levels &= ~claim_bit;
        entry.output_mask &= ~claim_bit;
        entry.pullup_mask &= ~claim_bit;
        entry.wired_and_mask &= ~claim_bit;
        reevaluate_ownership(port_idx, bit_idx);
    }
}

void PinMux::release_pin_by_address(u16 pin_address, u8 bit_index, PinOwner owner) noexcept
{
    auto it = addr_to_port_.find(pin_address);
    if (it != addr_to_port_.end()) {
        release_pin(it->second, bit_index, owner);
    }
}

void PinMux::update_pin(u8 port_idx, u8 bit_idx, PinOwner requester, bool is_output, bool level, bool pullup, bool wired_and) noexcept
{
    if (port_idx >= ports_.size() || bit_idx >= 8) return;

    PinEntry& entry = ports_[port_idx][bit_idx];
    const u32 owner_bit = 1U << static_cast<u32>(requester);

    const u32 old_drive = entry.drive_levels;
    const u32 old_output = entry.output_mask;
    const u32 old_pullup = entry.pullup_mask;
    const u32 old_wired = entry.wired_and_mask;

    const u32 new_drive = level ? (old_drive | owner_bit) : (old_drive & ~owner_bit);
    const u32 new_output = is_output ? (old_output | owner_bit) : (old_output & ~owner_bit);
    const u32 new_pullup = pullup ? (old_pullup | owner_bit) : (old_pullup & ~owner_bit);
    const u32 new_wired = wired_and ? (old_wired | owner_bit) : (old_wired & ~owner_bit);

    if (new_drive == old_drive && new_output == old_output &&
        new_pullup == old_pullup && new_wired == old_wired) {
        return;
    }

    entry.drive_levels = new_drive;
    entry.output_mask = new_output;
    entry.pullup_mask = new_pullup;
    entry.wired_and_mask = new_wired;

    // Fast path: if owner cache is valid, requester is not the current owner,
    // and the current owner is not in wired-AND mode, this update cannot alter
    // the effective pin state.
    if (entry.active_claims == entry.last_claims_for_owner_ &&
        static_cast<u8>(requester) != entry.cached_owner_ &&
        (new_wired & (1U << entry.cached_owner_)) == 0U &&
        !entry.state.is_wired_and) {
        return;
    }

    reevaluate_ownership(port_idx, bit_idx);
}

void PinMux::update_pin_by_address(u16 pin_address, u8 bit_index, PinOwner requester, bool is_output, bool level, bool pullup, bool wired_and) noexcept
{
    auto it = addr_to_port_.find(pin_address);
    if (it != addr_to_port_.end()) {
        update_pin(it->second, bit_index, requester, is_output, level, pullup, wired_and);
    }
}

void PinMux::update_analog_pin_by_address(u16 pin_address, u8 bit_index, PinOwner requester, double voltage) noexcept
{
    auto it = addr_to_port_.find(pin_address);
    if (it == addr_to_port_.end()) return;
    u8 port_idx = it->second;
    if (port_idx >= ports_.size() || bit_index >= 8) return;

    const double sanitized = (!std::isfinite(voltage) || voltage < 0.0) ? 0.0 : voltage;
    PinEntry& entry = ports_[port_idx][bit_index];
    entry.state.voltage = sanitized;
    if (callback_) {
        entry.last_sent_state_.voltage = sanitized;
        callback_(port_idx, bit_index, entry.state);
    }
    if (bus_) bus_->propagate_analog_pin_change(pin_address, bit_index, sanitized);
}

void PinMux::update_pullup_suppressed(bool suppressed) noexcept
{
    if (pullup_suppressed_ == suppressed) return;
    pullup_suppressed_ = suppressed;

    // re-evaluate all pins
    for (u8 p = 0; p < static_cast<u8>(ports_.size()); ++p) {
        for (u8 b = 0; b < 8; ++b) {
            reevaluate_ownership(p, b);
        }
    }
}

PinState PinMux::get_state(u8 port_idx, u8 bit_idx) const noexcept
{
    if (port_idx >= ports_.size() || bit_idx >= 8) return {};
    return ports_[port_idx][bit_idx].state;
}

PinState PinMux::get_state_by_address(u16 pin_address, u8 bit_index) const noexcept
{
    auto it = addr_to_port_.find(pin_address);
    if (it == addr_to_port_.end()) return {};
    return get_state(it->second, bit_index);
}

void PinMux::set_callback(PinChangeCallback callback) noexcept
{
    callback_ = callback;
}

void PinMux::reset() noexcept {
    pullup_suppressed_ = false;
    for (std::size_t p = 0; p < ports_.size(); ++p) {
        for (std::size_t b = 0; b < ports_[p].size(); ++b) {
            PinEntry& entry = ports_[p][b];
            entry.active_claims = (1U << static_cast<u8>(PinOwner::gpio));
            entry.drive_levels = 0;
            entry.output_mask = 0;
            entry.pullup_mask = 0;
            entry.wired_and_mask = 0;
            entry.state.voltage = 0.0;
            reevaluate_ownership(static_cast<u8>(p), static_cast<u8>(b));
        }
    }
}

void PinMux::reevaluate_ownership(u8 port_idx, u8 bit_idx) noexcept
{
    auto& entry = ports_[port_idx][bit_idx];
    PinOwner highest_owner = PinOwner::gpio;

    if (entry.active_claims == entry.last_claims_for_owner_) {
        highest_owner = static_cast<PinOwner>(entry.cached_owner_);
    } else {
        entry.last_claims_for_owner_ = entry.active_claims;
        u8 highest_prio = 0;
        highest_owner = PinOwner::gpio;
        u32 claims = entry.active_claims;
        while (claims) {
            const int bit = __builtin_ctz(claims);
            claims &= claims - 1;
            const PinOwner owner = static_cast<PinOwner>(bit);
            const u8 prio = get_pin_priority(owner);
            if (prio >= highest_prio) {
                highest_prio = prio;
                highest_owner = owner;
            }
        }
        entry.cached_owner_ = static_cast<u8>(highest_owner);
    }

    entry.state.owner = highest_owner;
    const u32 highest_owner_bit = (1U << static_cast<u32>(highest_owner));

    // Check if the highest priority owner wants Wired-AND
    bool is_wired_and = (entry.wired_and_mask & highest_owner_bit) != 0;
    entry.state.is_wired_and = is_wired_and;

    if (is_wired_and) {
        // In Wired-AND mode, the level is LOW if ANY output drives LOW, or if
        // an external input (non-wired-and claimant such as GPIO input) is LOW.
        u32 active_outputs = entry.active_claims & entry.output_mask;
        bool all_outputs_high = (active_outputs == 0) ||
                                ((entry.drive_levels & active_outputs) == active_outputs);
        if (!all_outputs_high) {
            entry.state.drive_level = false;
        } else {
            bool ext_low = false;
            bool found_non_wa = false;
            u32 claims = entry.active_claims;
            while (claims) {
                const int bit = __builtin_ctz(claims);
                claims &= claims - 1;
                if (!(entry.wired_and_mask & (1U << bit)) && (entry.output_mask & (1U << bit))) {
                    found_non_wa = true;
                    if (!(entry.drive_levels & (1U << bit))) {
                        ext_low = true;
                        break;
                    }
                }
            }
            if (active_outputs == 0) {
                entry.state.drive_level = found_non_wa ? !ext_low : true;
            } else {
                entry.state.drive_level = !ext_low;
            }
        }
    } else {
        // Drive level follows the highest priority owner
        entry.state.drive_level = (entry.drive_levels & highest_owner_bit) != 0;
    }

    // Composite output state
    entry.state.is_output = (entry.output_mask & highest_owner_bit) != 0;

    // Composite pullup state
    entry.state.pullup_enabled = ((entry.pullup_mask & highest_owner_bit) != 0) && !pullup_suppressed_;
 
    if (callback_) {
        const auto& st = entry.state;
        auto& ls = entry.last_sent_state_;
        if (st.owner != ls.owner || st.drive_level != ls.drive_level ||
            st.is_output != ls.is_output || st.pullup_enabled != ls.pullup_enabled ||
            st.is_wired_and != ls.is_wired_and || st.voltage != ls.voltage) {
            ls = st;
            callback_(port_idx, bit_idx, st);
        }
    }
}

} // namespace vioavr::core
