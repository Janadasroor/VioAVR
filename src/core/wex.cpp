#include "vioavr/core/wex.hpp"

namespace vioavr::core {

Wex::Wex(std::string name, const WexDescriptor& desc) noexcept
    : name_(std::move(name)), desc_(desc) {
    size_t ri = 0;
    auto add_range = [&](u16 addr) {
        if (addr == 0U) return;
        for (size_t j = 0; j < ri; ++j) {
            if (addr >= ranges_[j].begin && addr <= ranges_[j].end) return;
        }
        for (size_t j = 0; j < ri; ++j) {
            if (ranges_[j].end < 0xFFFFU && addr == static_cast<u16>(ranges_[j].end + 1U)) {
                ranges_[j].end = addr;
                return;
            }
            if (ranges_[j].begin > 0U && addr == static_cast<u16>(ranges_[j].begin - 1U)) {
                ranges_[j].begin = addr;
                return;
            }
        }
        if (ri < ranges_.size()) {
            ranges_[ri++] = {addr, addr};
        }
    };

    add_range(desc_.ctrl_address);
    add_range(desc_.dtboth_address);
    add_range(desc_.dtls_address);
    add_range(desc_.dths_address);
    add_range(desc_.dtbothbuf_address);
    add_range(desc_.dtlsbuf_address);
    add_range(desc_.dthsbuf_address);
    add_range(desc_.outovdis_address);
    add_range(desc_.pgm_address);
    add_range(desc_.pgv_address);
    add_range(desc_.pgvbuf_address);
    add_range(desc_.status_address);
    add_range(desc_.faultctrl_address);
}

std::span<const AddressRange> Wex::mapped_ranges() const noexcept {
    size_t count = 0;
    while (count < ranges_.size() && (ranges_[count].begin != 0U || ranges_[count].end != 0U)) {
        ++count;
    }
    return {ranges_.data(), count};
}

void Wex::reset() noexcept {
    ctrl_ = 0U;
    dtboth_ = 0U;
    dtls_ = 0U;
    dths_ = 0U;
    dtbothbuf_ = 0U;
    dtlsbuf_ = 0U;
    dthsbuf_ = 0U;
    outovdis_ = 0U;
    pgm_ = 0U;
    pgv_ = 0U;
    pgvbuf_ = 0U;
    status_ = 0U;
    faultctrl_ = 0U;
    fault_active_ = false;
    last_wo_levels_ = 0U;
    dt_pending_.fill(false);
    dt_counters_.fill(0U);
}

void Wex::tick(u64 elapsed_cycles) noexcept {
    if (elapsed_cycles == 0U) return;
    for (size_t ch = 0; ch < dt_pending_.size(); ++ch) {
        if (!dt_pending_[ch]) continue;
        if (dt_counters_[ch] <= elapsed_cycles) {
            dt_counters_[ch] = 0U;
            dt_pending_[ch] = false;
        } else {
            dt_counters_[ch] = static_cast<u16>(dt_counters_[ch] - elapsed_cycles);
        }
    }
}

u8 Wex::read(u16 address) noexcept {
    if (desc_.ctrl_address != 0U && address == desc_.ctrl_address) return ctrl_;
    if (desc_.dtboth_address != 0U && address == desc_.dtboth_address) return dtboth_;
    if (desc_.dtls_address != 0U && address == desc_.dtls_address) return dtls_;
    if (desc_.dths_address != 0U && address == desc_.dths_address) return dths_;
    if (desc_.dtbothbuf_address != 0U && address == desc_.dtbothbuf_address) return dtbothbuf_;
    if (desc_.dtlsbuf_address != 0U && address == desc_.dtlsbuf_address) return dtlsbuf_;
    if (desc_.dthsbuf_address != 0U && address == desc_.dthsbuf_address) return dthsbuf_;
    if (desc_.outovdis_address != 0U && address == desc_.outovdis_address) return outovdis_;
    if (desc_.pgm_address != 0U && address == desc_.pgm_address) return pgm_;
    if (desc_.pgv_address != 0U && address == desc_.pgv_address) return pgv_;
    if (desc_.pgvbuf_address != 0U && address == desc_.pgvbuf_address) return pgvbuf_;
    if (desc_.status_address != 0U && address == desc_.status_address) return status_;
    if (desc_.faultctrl_address != 0U && address == desc_.faultctrl_address) return faultctrl_;
    return 0U;
}

void Wex::write(u16 address, u8 value) noexcept {
    if (desc_.ctrl_address != 0U && address == desc_.ctrl_address) {
        ctrl_ = value;
    } else if (desc_.dtboth_address != 0U && address == desc_.dtboth_address) {
        dtboth_ = value;
        dtls_ = value;
        dths_ = value;
    } else if (desc_.dtls_address != 0U && address == desc_.dtls_address) {
        dtls_ = value;
    } else if (desc_.dths_address != 0U && address == desc_.dths_address) {
        dths_ = value;
    } else if (desc_.dtbothbuf_address != 0U && address == desc_.dtbothbuf_address) {
        dtbothbuf_ = value;
        dtlsbuf_ = value;
        dthsbuf_ = value;
        status_ |= static_cast<u8>(STATUS_DTLSBUFV_MASK | STATUS_DTHSBUFV_MASK);
    } else if (desc_.dtlsbuf_address != 0U && address == desc_.dtlsbuf_address) {
        dtlsbuf_ = value;
        status_ |= STATUS_DTLSBUFV_MASK;
    } else if (desc_.dthsbuf_address != 0U && address == desc_.dthsbuf_address) {
        dthsbuf_ = value;
        status_ |= STATUS_DTHSBUFV_MASK;
    } else if (desc_.outovdis_address != 0U && address == desc_.outovdis_address) {
        outovdis_ = value;
    } else if (desc_.pgm_address != 0U && address == desc_.pgm_address) {
        pgm_ = value;
    } else if (desc_.pgv_address != 0U && address == desc_.pgv_address) {
        pgv_ = value;
    } else if (desc_.pgvbuf_address != 0U && address == desc_.pgvbuf_address) {
        pgvbuf_ = value;
        status_ |= STATUS_PGVBUFV_MASK;
    } else if (desc_.status_address != 0U && address == desc_.status_address) {
        // W1C status bits
        status_ &= static_cast<u8>(~value);
        if ((value & STATUS_FAULT_MASK) != 0U) {
            fault_active_ = false;
        }
    } else if (desc_.faultctrl_address != 0U && address == desc_.faultctrl_address) {
        faultctrl_ = value;
    }
}

void Wex::on_update() noexcept {
    if ((status_ & STATUS_DTLSBUFV_MASK) != 0U) {
        dtls_ = dtlsbuf_;
    }
    if ((status_ & STATUS_DTHSBUFV_MASK) != 0U) {
        dths_ = dthsbuf_;
    }
    if ((status_ & (STATUS_DTLSBUFV_MASK | STATUS_DTHSBUFV_MASK)) ==
        (STATUS_DTLSBUFV_MASK | STATUS_DTHSBUFV_MASK)) {
        dtboth_ = dtbothbuf_;
    }
    if ((status_ & STATUS_PGVBUFV_MASK) != 0U) {
        pgv_ = pgvbuf_;
    }
    status_ &= static_cast<u8>(~(STATUS_DTLSBUFV_MASK | STATUS_DTHSBUFV_MASK | STATUS_PGVBUFV_MASK));
}

void Wex::set_wo_level(u8 channel, bool raw_wo) noexcept {
    if (channel >= dt_pending_.size()) return;
    const u8 mask = static_cast<u8>(1U << channel);
    const bool old_wo = (last_wo_levels_ & mask) != 0U;
    if (old_wo == raw_wo) return;

    if (raw_wo) {
        last_wo_levels_ |= mask;
    } else {
        last_wo_levels_ &= static_cast<u8>(~mask);
    }

    const u8 dt_cycles = raw_wo ? dths_ : dtls_;
    if (dt_enabled_for_channel(channel) && dt_cycles > 0U) {
        dt_pending_[channel] = true;
        dt_counters_[channel] = dt_cycles;
    }
}

void Wex::trigger_fault(bool active) noexcept {
    fault_active_ = active;
    if (active) {
        status_ |= STATUS_FAULT_MASK;
    }
}

bool Wex::dt_enabled_for_channel(u8 channel) const noexcept {
    return (ctrl_ & static_cast<u8>(1U << channel)) != 0U;
}

bool Wex::get_output_level(u8 channel, bool raw_wo) const noexcept {
    if (channel >= dt_pending_.size()) return false;
    const u8 mask = static_cast<u8>(1U << channel);

    // Fault shutoff overrides outputs unless masked by OUTOVDIS
    if (fault_active() && (outovdis_ & mask) == 0U) {
        return false;
    }
    // Pattern generation override
    if ((pgm_ & mask) != 0U) {
        return (pgv_ & mask) != 0U;
    }
    // Dead-time blanking window
    if (dt_pending_[channel]) {
        return false;
    }
    return raw_wo;
}

} // namespace vioavr::core
