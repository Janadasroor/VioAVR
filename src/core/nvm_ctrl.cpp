#include "vioavr/core/nvm_ctrl.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/logger.hpp"
#include <algorithm>

namespace vioavr::core {

NvmCtrl::NvmCtrl(const NvmCtrlDescriptor& desc) : desc_(desc) {
    if (desc_.ctrla_address != 0U) {
        // Collect all registers and group into ranges (skip unmapped 16-bit pairs to avoid mapping 0x0001/R1)
        std::vector<u16> addrs = {
            desc_.ctrla_address, desc_.ctrlb_address, desc_.status_address,
            desc_.intctrl_address, desc_.intflags_address
        };
        if (desc_.data_address != 0U) {
            addrs.push_back(desc_.data_address);
            addrs.push_back(static_cast<u16>(desc_.data_address + 1U));
        }
        if (desc_.addr_address != 0U) {
            addrs.push_back(desc_.addr_address);
            addrs.push_back(static_cast<u16>(desc_.addr_address + 1U));
            if (desc_.family == NvmFamily::Dx || desc_.family == NvmFamily::Ex) {
                addrs.push_back(static_cast<u16>(desc_.addr_address + 2U));
            }
        }
        std::sort(addrs.begin(), addrs.end());
        
        size_t ri = 0;
        for (u16 addr : addrs) {
            if (addr == 0) continue;
            if (ri > 0 && addr == ranges_[ri-1].end + 1) {
                ranges_[ri-1].end = addr;
            } else if (ri < ranges_.size()) {
                ranges_[ri++] = {addr, addr};
            }
        }
    }
}

std::span<const AddressRange> NvmCtrl::mapped_ranges() const noexcept {
    size_t count = 0;
    while (count < ranges_.size() && ranges_[count].begin != 0) count++;
    return {ranges_.data(), count};
}

u8 NvmCtrl::read(u16 address) noexcept {
    if (desc_.ctrla_address != 0U && address == desc_.ctrla_address) return ctrla_;
    if (desc_.ctrlb_address != 0U && address == desc_.ctrlb_address) return ctrlb_;
    if (desc_.status_address != 0U && address == desc_.status_address) return status_;
    if (desc_.intctrl_address != 0U && address == desc_.intctrl_address) return intctrl_;
    if (desc_.intflags_address != 0U && address == desc_.intflags_address) return intflags_;
    
    if (desc_.data_address != 0U) {
        if (address == desc_.data_address) return static_cast<u8>(data_ & 0xFFU);
        if (address == static_cast<u16>(desc_.data_address + 1U)) return static_cast<u8>((data_ >> 8U) & 0xFFU);
    }

    if (desc_.addr_address != 0U) {
        if (address == desc_.addr_address) return static_cast<u8>(addr_ & 0xFFU);
        if (address == static_cast<u16>(desc_.addr_address + 1U)) return static_cast<u8>((addr_ >> 8U) & 0xFFU);
        if ((desc_.family == NvmFamily::Dx || desc_.family == NvmFamily::Ex) &&
            address == static_cast<u16>(desc_.addr_address + 2U)) {
            return static_cast<u8>((addr_ >> 16U) & 0xFFU);
        }
    }

    return 0x00;
}

void NvmCtrl::write(u16 address, u8 value) noexcept {
    if (address == desc_.ctrla_address) {
        if (ccp_check_ && !ccp_check_()) return; // CCP=SPM (0x9D) required
        if (busy()) return; // Ignore command writes while busy (NVM-04)
        ctrla_ = value & 0x7FU; // Only CMD bits are writable in CTRLA for now
        if (ctrla_ != 0) {
            // Family-aware busy model (see NvmFamily in device.hpp).
            // Cycle counts assume 16MHz: page op ~4ms (64000), CHER ~100ms.
            bool flash_busy = false;
            bool ee_busy = false;
            busy_cycles_ = 64000U;
            const u8 cmd = ctrla_;
            if (desc_.family == NvmFamily::Dx) {
                if (cmd == 0x01) { // NOOP
                    busy_cycles_ = 1U;
                } else if (cmd == 0x02 || cmd == 0x08) { // FLWR / FLPER
                    flash_busy = true;
                } else if (cmd >= 0x09U && cmd <= 0x0DU) { // FLMPER2..32
                    flash_busy = true;
                    busy_cycles_ = 64000U * (1U << (cmd - 0x09U + 1U));
                } else if (cmd == 0x12 || cmd == 0x13 || cmd == 0x18
                        || (cmd >= 0x19U && cmd <= 0x1DU)) { // EE cmds
                    ee_busy = true;
                } else if (cmd == 0x20) { // CHER
                    flash_busy = true;
                    ee_busy = true;
                    busy_cycles_ = 1600000U;
                } else if (cmd == 0x30) { // EECHER
                    ee_busy = true;
                    busy_cycles_ = 1600000U;
                } else {
                    flash_busy = true;
                }
            } else if (desc_.family == NvmFamily::Ex) {
                if (cmd == 0x01 || cmd == 0x0FU || cmd == 0x1FU) { // NOOP/PBCLR
                    busy_cycles_ = 1U;
                } else if (cmd == 0x04 || cmd == 0x05 || cmd == 0x08) { // FLPW/FLPERW/FLPER
                    flash_busy = true;
                } else if (cmd >= 0x09U && cmd <= 0x0DU) { // FLMPERn
                    flash_busy = true;
                    busy_cycles_ = 64000U * (1U << (cmd - 0x09U + 1U));
                } else if (cmd == 0x14 || cmd == 0x15 || cmd == 0x17) { // EE cmds
                    ee_busy = true;
                } else if (cmd == 0x20) { // CHER
                    flash_busy = true;
                    ee_busy = true;
                    busy_cycles_ = 1600000U;
                } else if (cmd == 0x30) { // EECHER
                    ee_busy = true;
                    busy_cycles_ = 1600000U;
                } else {
                    flash_busy = true;
                }
            } else if (desc_.family == NvmFamily::Xmega) {
                if (cmd == 0x00U || cmd == 0x26U || cmd == 0x36U) { // NOOP / erase page buffer
                    busy_cycles_ = 1U;
                } else if (cmd == 0x40U) { // CHIPERASE
                    flash_busy = true;
                    ee_busy = true;
                    busy_cycles_ = 1600000U;
                } else if (cmd >= 0x30U && cmd <= 0x35U) { // EEPROM commands
                    ee_busy = true;
                } else {
                    flash_busy = true;
                }
            } else {
                // Legacy megaAVR-0/tiny mapping (unchanged behavior).
                switch (cmd) {
                    case 0x04: case 0x09: // PBC / EEPBC — immediate
                        busy_cycles_ = 1;
                        break;
                    case 0x05: // CHER — long (~100ms at 16MHz)
                        busy_cycles_ = 1600000U;
                        break;
                    default:
                        busy_cycles_ = 64000U; // ~4ms at 16MHz for erase/write
                        break;
                }
                flash_busy = (cmd >= 1 && cmd <= 5);
                ee_busy = (cmd >= 6 && cmd <= 8);
            }
            set_busy(flash_busy, ee_busy);
            if (bus_) {
                busy_cycles_ = 0U; // MemoryBus::catch_up_to() owns the unified busy timer (NVM-01)
                bus_->execute_nvm_command(ctrla_, addr_, data_);
            }
        }
    } else if (address == desc_.ctrlb_address) {
        auto check = ccp_ioreg_check_ ? ccp_ioreg_check_ : ccp_check_;
        if (check && !check()) return; // CCP=IOREG (0xD8) required (NVM-02)
        ctrlb_ = value;
    } else if (address == desc_.status_address) {
        // Status bits are usually read-only or cleared by HW
    } else if (address == desc_.intctrl_address) {
        intctrl_ = value;
        update_interrupt_state();
    } else if (address == desc_.intflags_address) {
        intflags_ &= ~value; // Clear on write 1
        update_interrupt_state();
    } else if (desc_.data_address != 0U && address == desc_.data_address) {
        data_ = (data_ & 0xFF00U) | value;
    } else if (desc_.data_address != 0U && address == static_cast<u16>(desc_.data_address + 1U)) {
        data_ = (data_ & 0x00FFU) | (static_cast<u16>(value) << 8U);
    } else if (desc_.addr_address != 0U && address == desc_.addr_address) {
        addr_ = (addr_ & 0xFFFFFF00U) | value;
    } else if (desc_.addr_address != 0U && address == static_cast<u16>(desc_.addr_address + 1U)) {
        addr_ = (addr_ & 0xFFFF00FFU) | (static_cast<u32>(value) << 8U);
    } else if (desc_.addr_address != 0U &&
               (desc_.family == NvmFamily::Dx || desc_.family == NvmFamily::Ex) &&
               address == static_cast<u16>(desc_.addr_address + 2U)) {
        addr_ = (addr_ & 0xFF00FFFFU) | (static_cast<u32>(value) << 16U);
    }
}

void NvmCtrl::tick(u64 cycles) noexcept {
    // When attached to MemoryBus, MemoryBus::catch_up_to() is the single busy timer (NVM-01).
    if (bus_) return;
    if (busy_cycles_ > 0U) {
        if (cycles >= busy_cycles_) {
            busy_cycles_ = 0U;
            set_busy(false, false);
            clear_command();
            set_done();
            update_interrupt_state();
        } else {
            busy_cycles_ -= static_cast<u32>(cycles);
        }
    }
}

void NvmCtrl::reset() noexcept {
    ctrla_ = 0;
    ctrlb_ = 0;
    status_ = 0;
    intctrl_ = 0;
    intflags_ = 0;
    addr_ = 0;
    data_ = 0;
    busy_cycles_ = 0;
    set_interrupt_pending(false);
}

bool NvmCtrl::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if ((intctrl_ & 0x01U) && (intflags_ & 0x01U)) {
        request = {desc_.vector_index, 0U};
        return true;
    }
    return false;
}

bool NvmCtrl::consume_interrupt_request(InterruptRequest& request) noexcept {
    // INTFLAGS.EEREADY is W1C — do not auto-clear on vector dispatch (NVM-06).
    if (!pending_interrupt_request(request)) return false;
    update_interrupt_state();
    return true;
}

void NvmCtrl::update_interrupt_state() noexcept {
    InterruptRequest req;
    set_interrupt_pending(pending_interrupt_request(req));
}

} // namespace vioavr::core
