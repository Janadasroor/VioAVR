#include "vioavr/core/cfd.hpp"
#include "vioavr/core/memory_bus.hpp"

namespace vioavr::core {

Cfd::Cfd(const CfdDescriptor& desc) noexcept : desc_(desc) {
    if (desc_.xfdcsr_address != 0) {
        ranges_[0] = {desc_.xfdcsr_address, static_cast<u16>(desc_.xfdcsr_address + 3)};
    }
}

std::span<const AddressRange> Cfd::mapped_ranges() const noexcept {
    return {ranges_.data(), desc_.xfdcsr_address != 0 ? 1U : 0U};
}

void Cfd::reset() noexcept {
    xfdcsr_ = 0;
    clkdiv_ = 0;
    intflags_ = 0;
    intctrl_ = 0;
    int_pending_ = false;
    edge_counter_ = 0;
    set_interrupt_pending(false);
}

void Cfd::on_edge() noexcept {
    edge_counter_ = 0;
    intflags_ &= ~0x02;
    update_interrupt_pending();
}

void Cfd::tick(u64 elapsed_cycles) noexcept {
    if (!(xfdcsr_ & 0x01U)) return;
    u64 limit = 1024; // default: failure after ~1024 cycles
    if (xfdcsr_ & 0x40U) limit = 4096;
    else if (xfdcsr_ & 0x20U) limit = 256;
    else if (xfdcsr_ & 0x10U) limit = 128;
    edge_counter_ += elapsed_cycles;
    if (edge_counter_ >= limit) {
        intflags_ |= 0x02U;
        update_interrupt_pending();
    }
}

u8 Cfd::read(u16 address) noexcept {
    if (desc_.xfdcsr_address == 0U || address < desc_.xfdcsr_address) return 0;
    u16 offset = static_cast<u16>(address - desc_.xfdcsr_address);
    switch (offset) {
        case 0: return xfdcsr_;
        case 1: return clkdiv_;
        case 2: return intflags_;
        case 3: return intctrl_;
        default: return 0;
    }
}

void Cfd::write(u16 address, u8 value) noexcept {
    if (desc_.xfdcsr_address == 0U || address < desc_.xfdcsr_address) return;
    u16 offset = static_cast<u16>(address - desc_.xfdcsr_address);
    switch (offset) {
        case 0: xfdcsr_ = (xfdcsr_ & 0x02U) | (value & 0xFDU); break;
        case 1: clkdiv_ = value; break;
        case 2:
            intflags_ &= ~(value & 0x03U);
            update_interrupt_pending();
            break;
        case 3:
            intctrl_ = value & 0x03U;
            update_interrupt_pending();
            break;
    }
}

void Cfd::update_interrupt_pending() noexcept {
    int_pending_ = (intflags_ & intctrl_) != 0U;
    set_interrupt_pending(int_pending_);
}

bool Cfd::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if (int_pending_ && desc_.vector_index != 0xFFU) {
        request.vector_index = desc_.vector_index;
        return true;
    }
    return false;
}

bool Cfd::consume_interrupt_request(InterruptRequest& request) noexcept {
    if (int_pending_ && desc_.vector_index != 0xFFU) {
        request.vector_index = desc_.vector_index;
        // W1C flags remain pending until firmware clears them (CFD-02).
        return true;
    }
    return false;
}

} // namespace vioavr::core
