#include "vioavr/core/dma.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/logger.hpp"
#include <algorithm>
#include <vector>

namespace vioavr::core {

Dma::Dma(const DmaDescriptor& desc) : desc_(desc) {
    std::vector<u16> addrs;
    auto add_if_valid = [&](u16 addr) {
        if (addr != 0) addrs.push_back(addr);
    };

    add_if_valid(desc_.ctrla_address);
    add_if_valid(desc_.status_address);
    add_if_valid(desc_.intctrl_address);
    add_if_valid(desc_.intflags_address);
    add_if_valid(desc_.dbgctrl_address);

    for (u8 i = 0; i < desc_.channel_count; ++i) {
        const auto& c = desc_.channels[i];
        add_if_valid(c.ctrla_address);
        add_if_valid(c.ctrlb_address);
        add_if_valid(c.addrctrl_address);
        if (c.srcaddr_address != 0U) {
            add_if_valid(c.srcaddr_address);
            add_if_valid(c.srcaddr_address + 1U);
            if (desc_.xmega_layout) add_if_valid(c.srcaddr_address + 2U);
        }
        if (c.dstaddr_address != 0U) {
            add_if_valid(c.dstaddr_address);
            add_if_valid(c.dstaddr_address + 1U);
            if (desc_.xmega_layout) add_if_valid(c.dstaddr_address + 2U);
        }
        if (c.cnt_address != 0U) {
            add_if_valid(c.cnt_address);
            add_if_valid(c.cnt_address + 1U);
            if (desc_.xmega_layout) add_if_valid(c.cnt_address + 2U); // REPCNT
        }
        if (c.descaddr_address != 0U) { add_if_valid(c.descaddr_address); add_if_valid(c.descaddr_address + 1U); }
        add_if_valid(c.trigsrc_address);
        add_if_valid(c.intctrl_address);
        add_if_valid(c.intflags_address);
    }

    std::sort(addrs.begin(), addrs.end());
    addrs.erase(std::unique(addrs.begin(), addrs.end()), addrs.end());

    size_t count = 0;
    if (!addrs.empty()) {
        u16 start = addrs[0];
        u16 end = addrs[0];
        for (size_t i = 1; i < addrs.size(); ++i) {
            if (addrs[i] == end + 1) {
                end = addrs[i];
            } else {
                if (count < ranges_.size()) ranges_[count++] = {start, end};
                start = addrs[i];
                end = addrs[i];
            }
        }
        if (count < ranges_.size()) {
            ranges_[count++] = {start, end};
        }
    }
}

void Dma::reset() noexcept {
    ctrla_ = 0;
    status_ = 0;
    intctrl_ = 0;
    intflags_ = 0;
    dbgctrl_ = 0;
    last_channel_ = 0;
    for (auto& c : channels_) {
        c = Channel{};
    }
}

void Dma::sync_global_intflags() noexcept {
    u8 flags = 0;
    for (u8 i = 0; i < desc_.channel_count; ++i) {
        if (channels_[i].intflags & 0x01U) {
            flags |= static_cast<u8>(1U << i); // CHi TRNIF
        }
        if (channels_[i].intflags & 0x02U) {
            flags |= static_cast<u8>(1U << (i + 4U)); // CHi ERRIF
        }
    }
    intflags_ = flags;
}

u8 Dma::compute_status() const noexcept {
    u8 s = 0;
    for (u8 i = 0; i < desc_.channel_count && i < 4U; ++i) {
        if (channels_[i].pending_trigger) {
            s |= static_cast<u8>(1U << i); // CHiPEND
        }
        if (channels_[i].busy) {
            s |= static_cast<u8>(1U << (i + 4U)); // CHiBUSY
        }
    }
    return s;
}

void Dma::tick(u64 elapsed_cycles) noexcept {
    if (!is_enabled() || !bus_ || desc_.channel_count == 0U) return;

    const bool round_robin = desc_.xmega_layout
        ? ((ctrla_ & 0x03U) == 0x00U)
        : ((ctrla_ & 0x0CU) == 0x0CU);
    const u8 count = desc_.channel_count;
    const u8 start_idx = round_robin ? static_cast<u8>((last_channel_ + 1U) % count) : 0U;

    for (u8 offset = 0; offset < count; ++offset) {
        const u8 i = static_cast<u8>((start_idx + offset) % count);
        auto& c = channels_[i];
        if (c.pending_trigger && !c.busy && c.remaining_count > 0U) {
            start_transfer(i);
        }
        if (c.busy) {
            c.xfer.cycle_accumulator += elapsed_cycles;
            process_transfer_beats(i);
            last_channel_ = i;
        }
    }
}

void Dma::start_transfer(u8 channel_idx) noexcept {
    auto& c = channels_[channel_idx];
    c.busy = true;
    c.pending_trigger = false;
    c.burst_srcaddr = c.srcaddr;
    c.burst_dstaddr = c.dstaddr;
    if (desc_.xmega_layout) {
        c.ctrla &= static_cast<u8>(~0x10U); // Self-clear TRFREQ on start
        const u8 burstlen = c.ctrla & 0x03U;
        c.xfer.block_size = static_cast<u8>(1U << burstlen);
        c.xfer.trigact = (c.ctrla & 0x04U) ? 2U : 0U; // SINGLE = 1 burst per trigger
    } else {
        c.xfer.trigact = c.ctrlb & 0x03U;
        u8 burstlen = ((c.ctrla >> 2) & 0x03U);
        c.xfer.block_size = static_cast<u8>(1U << burstlen);
    }
    c.xfer.started = true;
    c.xfer.beats_in_burst = 0;

    switch (c.xfer.trigact) {
        case 0: c.xfer.beats_remaining = c.remaining_count; break;
        case 1: c.xfer.beats_remaining = c.remaining_count; break;
        case 2: c.xfer.beats_remaining = c.xfer.block_size; break;
        case 3: c.xfer.beats_remaining = c.xfer.block_size; break;
        default: c.xfer.beats_remaining = 1; break;
    }
}

void Dma::try_reload_descriptor(u8 channel_idx) noexcept {
    if (!bus_) return;
    auto& c = channels_[channel_idx];
    const auto& cd = desc_.channels[channel_idx];

    if (!reload_enabled(c.ctrlb) || cd.descaddr_address == 0) return;
    if (c.descaddr == 0 || c.descaddr > 0xFFF6U) return;

    // Descriptor layout in SRAM:
    //   +0: SRCADDR low, +1: SRCADDR high
    //   +2: DSTADDR low, +3: DSTADDR high
    //   +4: CNT low,     +5: CNT high
    //   +6: CTRLDATA     +7: (reserved)
    //   +8: NEXTDESC low,+9: NEXTDESC high
    u16 base = c.descaddr;

    u16 new_src = static_cast<u16>(bus_->read_data(base) | (static_cast<u16>(bus_->read_data(base + 1)) << 8));
    u16 new_dst = static_cast<u16>(bus_->read_data(base + 2) | (static_cast<u16>(bus_->read_data(base + 3)) << 8));
    u16 new_cnt = static_cast<u16>(bus_->read_data(base + 4) | (static_cast<u16>(bus_->read_data(base + 5)) << 8));
    u8  new_ctrldata = bus_->read_data(base + 6);
    u16 next_desc = static_cast<u16>(bus_->read_data(base + 8) | (static_cast<u16>(bus_->read_data(base + 9)) << 8));

    // Evaluate reload controls BEFORE overwriting active registers (DMA-03).
    // CTRLDATA: bits0-1 = SRCRELOAD, bits2-3 = DSTRELOAD, bit4 = CNTRELOAD
    const u8 srcreload = new_ctrldata & 0x03U;
    if (srcreload != 0U) {
        c.srcaddr = new_src;
    }

    const u8 dstreload = (new_ctrldata >> 2U) & 0x03U;
    if (dstreload != 0U) {
        c.dstaddr = new_dst;
    }

    if ((new_ctrldata & 0x10U) == 0U) {
        // CNTRELOAD: if bit4=0, reload counter from descriptor; if bit4=1, keep running count
        c.cnt = new_cnt;
        c.remaining_count = effective_transfer_count(new_cnt);
    }

    c.descaddr = next_desc;
}

void Dma::process_transfer_beats(u8 channel_idx) noexcept {
    if (!bus_) return;
    auto& c = channels_[channel_idx];

    while (c.xfer.beats_remaining > 0U && c.remaining_count > 0U) {
        u8 ws_src = bus_->get_wait_states(c.srcaddr);
        u8 ws_dst = bus_->get_wait_states(c.dstaddr);
        u16 beat_cost = static_cast<u16>(1 + ws_src + 1 + ws_dst);

        if (c.xfer.cycle_accumulator < beat_cost) break;

        u8 data = bus_->read_data(c.srcaddr);
        bus_->write_data(c.dstaddr, data);

        // Address increment from ADDRCTRL (if separate register) or CTRLA
        u8 srcinc, dstinc;
        if (desc_.xmega_layout) {
            // XMEGA DMA_CH.ADDRCTRL: bits [5:4]=SRCDIR, bits [1:0]=DESTDIR
            srcinc = (c.addrctrl >> 4U) & 0x03U;
            dstinc = c.addrctrl & 0x03U;
        } else if (desc_.channels[channel_idx].addrctrl_address != 0) {
            srcinc = (c.addrctrl >> 6) & 0x03U;
            dstinc = (c.addrctrl >> 4) & 0x03U;
        } else {
            srcinc = (c.ctrla >> 6) & 0x03U;
            dstinc = (c.ctrla >> 4) & 0x03U;
        }
        // 0=fixed, 1=inc, 2=dec, 3=fixed/reload (do not stride by +2; DMA-05)
        if (srcinc == 0x01U) c.srcaddr++;
        else if (srcinc == 0x02U) c.srcaddr--;
        if (dstinc == 0x01U) c.dstaddr++;
        else if (dstinc == 0x02U) c.dstaddr--;

        c.remaining_count--;
        c.xfer.beats_remaining--;
        c.xfer.beats_in_burst++;
        c.xfer.cycle_accumulator -= beat_cost;

        if (c.remaining_count == 0U) {
            bool repeat_block = false;
            if (desc_.xmega_layout) {
                const u8 srcreload = static_cast<u8>((c.addrctrl >> 6U) & 0x03U);
                const u8 dstreload = static_cast<u8>((c.addrctrl >> 2U) & 0x03U);
                // Block reload applies at end of block (even on repeat)
                if (srcreload == 1U) c.srcaddr = c.block_srcaddr;
                else if (srcreload == 2U) c.srcaddr = c.burst_srcaddr;
                if (dstreload == 1U) c.dstaddr = c.block_dstaddr;
                else if (dstreload == 2U) c.dstaddr = c.burst_dstaddr;

                const bool repeat_en = (c.ctrla & 0x20U) != 0U;
                if (repeat_en) {
                    if (c.infinite_repeat) {
                        repeat_block = true;
                    } else if (c.repcnt > 1U) {
                        c.repcnt--;
                        repeat_block = true;
                    } else {
                        c.repcnt = 0U;
                    }
                }
                if (!repeat_block) {
                    // Transaction end: reload src/dst if mode is TRANSACTION (3)
                    if (srcreload == 3U) c.srcaddr = c.srcaddr_init;
                    if (dstreload == 3U) c.dstaddr = c.dstaddr_init;
                    c.intflags |= 0x01U;
                    c.ctrlb |= 0x10U; // DMA_CH_TRNIF_bm
                    sync_global_intflags();
                } else {
                    c.remaining_count = effective_transfer_count(c.cnt);
                    c.block_srcaddr = c.srcaddr;
                    c.block_dstaddr = c.dstaddr;
                }
            } else {
                c.intflags |= 0x01U;
                sync_global_intflags();
            }

            c.busy = false;
            c.xfer.started = false;
            c.xfer.cycle_accumulator = 0;

            if (repeat_block) {
                start_transfer(channel_idx);
                return;
            }

            // Try to chain to next descriptor
            try_reload_descriptor(channel_idx);
            if (c.remaining_count > 0U) {
                start_transfer(channel_idx);
            }
            return;
        }
    }

    if (c.xfer.beats_remaining == 0U && c.remaining_count > 0U) {
        if (desc_.xmega_layout) {
            const u8 srcreload = static_cast<u8>((c.addrctrl >> 6U) & 0x03U);
            const u8 dstreload = static_cast<u8>((c.addrctrl >> 2U) & 0x03U);
            if (srcreload == 2U) c.srcaddr = c.burst_srcaddr;
            if (dstreload == 2U) c.dstaddr = c.burst_dstaddr;
        }
        switch (c.xfer.trigact) {
            case 0:
                c.busy = false;
                c.xfer.started = false;
                c.xfer.cycle_accumulator = 0;
                try_reload_descriptor(channel_idx);
                if (c.remaining_count > 0U) {
                    start_transfer(channel_idx);
                }
                break;
            case 1:
                c.xfer.beats_remaining = c.remaining_count;
                break;
            case 2:
                c.busy = false;
                c.xfer.started = false;
                c.xfer.cycle_accumulator = 0;
                break;
            case 3:
                c.xfer.beats_remaining = c.xfer.block_size;
                break;
        }
    }
}

std::span<const AddressRange> Dma::mapped_ranges() const noexcept {
    size_t count = 0;
    while (count < ranges_.size() && ranges_[count].begin != 0) count++;
    return {ranges_.data(), count};
}

u8 Dma::read(u16 address) noexcept {
    if (desc_.ctrla_address != 0U && address == desc_.ctrla_address) return ctrla_;
    if (desc_.status_address != 0U && address == desc_.status_address) return compute_status();
    if (desc_.intctrl_address != 0U && address == desc_.intctrl_address) return intctrl_;
    if (desc_.intflags_address != 0U && address == desc_.intflags_address) return intflags_;
    if (desc_.dbgctrl_address != 0U && address == desc_.dbgctrl_address) return dbgctrl_;

    for (u8 i = 0; i < desc_.channel_count; ++i) {
        const auto& cd = desc_.channels[i];
        auto& c = channels_[i];
        if (cd.ctrla_address != 0U && address == cd.ctrla_address) return c.ctrla;
        if (cd.ctrlb_address != 0U && address == cd.ctrlb_address) return c.ctrlb;
        if (cd.addrctrl_address != 0U && address == cd.addrctrl_address) return c.addrctrl;
        if (cd.srcaddr_address != 0U) {
            if (address == cd.srcaddr_address) return static_cast<u8>(c.srcaddr & 0xFFU);
            if (address == static_cast<u16>(cd.srcaddr_address + 1U)) return static_cast<u8>((c.srcaddr >> 8U) & 0xFFU);
            if (desc_.xmega_layout && address == static_cast<u16>(cd.srcaddr_address + 2U)) return c.srcaddr2;
        }
        if (cd.dstaddr_address != 0U) {
            if (address == cd.dstaddr_address) return static_cast<u8>(c.dstaddr & 0xFFU);
            if (address == static_cast<u16>(cd.dstaddr_address + 1U)) return static_cast<u8>((c.dstaddr >> 8U) & 0xFFU);
            if (desc_.xmega_layout && address == static_cast<u16>(cd.dstaddr_address + 2U)) return c.dstaddr2;
        }
        if (cd.cnt_address != 0U) {
            const u16 cnt_rb = static_cast<u16>(c.remaining_count & 0xFFFFU);
            if (address == cd.cnt_address) return static_cast<u8>(cnt_rb & 0xFFU);
            if (address == static_cast<u16>(cd.cnt_address + 1U)) return static_cast<u8>((cnt_rb >> 8U) & 0xFFU);
            if (desc_.xmega_layout && address == static_cast<u16>(cd.cnt_address + 2U)) return c.repcnt;
        }
        if (cd.descaddr_address != 0U) {
            if (address == cd.descaddr_address) return static_cast<u8>(c.descaddr & 0xFFU);
            if (address == static_cast<u16>(cd.descaddr_address + 1U)) return static_cast<u8>((c.descaddr >> 8U) & 0xFFU);
        }
        if (cd.trigsrc_address != 0U && address == cd.trigsrc_address) return c.trigsrc;
        if (cd.intctrl_address != 0U && address == cd.intctrl_address) return c.intctrl;
        if (cd.intflags_address != 0U && address == cd.intflags_address) return c.intflags;
    }

    return 0;
}

void Dma::write(u16 address, u8 value) noexcept {
    if (desc_.ctrla_address != 0U && address == desc_.ctrla_address) {
        if (desc_.xmega_layout && (value & 0x40U) != 0U) {
            reset();
            return;
        }
        ctrla_ = value;
    } else if (desc_.status_address != 0U && address == desc_.status_address) {
        // Read-only status register
    } else if (desc_.intctrl_address != 0U && address == desc_.intctrl_address) {
        intctrl_ = value;
    } else if (desc_.intflags_address != 0U && address == desc_.intflags_address) {
        // W1C global flags mirrored to per-channel flags (DMA-02)
        for (u8 i = 0; i < desc_.channel_count; ++i) {
            if (value & static_cast<u8>(1U << i)) {
                channels_[i].intflags &= static_cast<u8>(~0x01U);
                if (desc_.xmega_layout) channels_[i].ctrlb &= static_cast<u8>(~0x10U);
            }
            if (value & static_cast<u8>(1U << (i + 4U))) {
                channels_[i].intflags &= static_cast<u8>(~0x02U);
                if (desc_.xmega_layout) channels_[i].ctrlb &= static_cast<u8>(~0x20U);
            }
        }
        sync_global_intflags();
    } else if (desc_.dbgctrl_address != 0U && address == desc_.dbgctrl_address) {
        dbgctrl_ = value;
    } else {
        for (u8 i = 0; i < desc_.channel_count; ++i) {
            const auto& cd = desc_.channels[i];
            auto& c = channels_[i];
            if (cd.ctrla_address != 0U && address == cd.ctrla_address) {
                const bool was_enabled = channel_enabled(c.ctrla);
                const bool now_enabled = channel_enabled(value);
                c.ctrla = value;
                if (!was_enabled && now_enabled) {
                    // Only reload on 0 -> 1 ENABLE transition; 0 maps to 65536 (DMA-01, DMA-06)
                    c.remaining_count = effective_transfer_count(c.cnt);
                    c.srcaddr_init = c.srcaddr;
                    c.dstaddr_init = c.dstaddr;
                    c.block_srcaddr = c.srcaddr;
                    c.block_dstaddr = c.dstaddr;
                    if (desc_.xmega_layout) {
                        c.infinite_repeat = ((value & 0x20U) != 0U && c.repcnt == 0U);
                    }
                } else if (!now_enabled) {
                    c.busy = false;
                    c.pending_trigger = false;
                    c.infinite_repeat = false;
                    c.xfer.started = false;
                    c.xfer.beats_remaining = 0;
                    c.xfer.cycle_accumulator = 0;
                }
                if (desc_.xmega_layout && now_enabled && (value & 0x10U) != 0U) {
                    // XMEGA software transfer request (TRFREQ): self-clearing trigger
                    c.pending_trigger = true;
                    c.ctrla &= static_cast<u8>(~0x10U);
                }
            } else if (cd.ctrlb_address != 0U && address == cd.ctrlb_address) {
                if (desc_.xmega_layout) {
                    // Bits 5:4 (ERRIF/TRNIF) are W1C; bits 3:0 (ERRINTLVL/TRNINTLVL) are RW.
                    const u8 keep_flags = static_cast<u8>((c.ctrlb & 0x30U) & static_cast<u8>(~value));
                    c.ctrlb = static_cast<u8>((value & 0x0FU) | keep_flags);
                    if ((value & 0x10U) != 0U) c.intflags &= static_cast<u8>(~0x01U);
                    if ((value & 0x20U) != 0U) c.intflags &= static_cast<u8>(~0x02U);
                    sync_global_intflags();
                } else {
                    c.ctrlb = value;
                }
            } else if (cd.addrctrl_address != 0U && address == cd.addrctrl_address) {
                c.addrctrl = value;
            } else if (cd.srcaddr_address != 0U && address == cd.srcaddr_address) {
                c.srcaddr = static_cast<u16>((c.srcaddr & 0xFF00U) | value);
            } else if (cd.srcaddr_address != 0U && address == static_cast<u16>(cd.srcaddr_address + 1U)) {
                c.srcaddr = static_cast<u16>((c.srcaddr & 0x00FFU) | (static_cast<u16>(value) << 8U));
            } else if (desc_.xmega_layout && cd.srcaddr_address != 0U && address == static_cast<u16>(cd.srcaddr_address + 2U)) {
                c.srcaddr2 = value;
            } else if (cd.dstaddr_address != 0U && address == cd.dstaddr_address) {
                c.dstaddr = static_cast<u16>((c.dstaddr & 0xFF00U) | value);
            } else if (cd.dstaddr_address != 0U && address == static_cast<u16>(cd.dstaddr_address + 1U)) {
                c.dstaddr = static_cast<u16>((c.dstaddr & 0x00FFU) | (static_cast<u16>(value) << 8U));
            } else if (desc_.xmega_layout && cd.dstaddr_address != 0U && address == static_cast<u16>(cd.dstaddr_address + 2U)) {
                c.dstaddr2 = value;
            } else if (cd.cnt_address != 0U && address == cd.cnt_address) {
                c.cnt = static_cast<u16>((c.cnt & 0xFF00U) | value);
                if (!channel_enabled(c.ctrla)) c.remaining_count = effective_transfer_count(c.cnt);
            } else if (cd.cnt_address != 0U && address == static_cast<u16>(cd.cnt_address + 1U)) {
                c.cnt = static_cast<u16>((c.cnt & 0x00FFU) | (static_cast<u16>(value) << 8U));
                if (!channel_enabled(c.ctrla)) c.remaining_count = effective_transfer_count(c.cnt);
            } else if (desc_.xmega_layout && cd.cnt_address != 0U && address == static_cast<u16>(cd.cnt_address + 2U)) {
                c.repcnt = value;
            } else if (cd.descaddr_address != 0U && address == cd.descaddr_address) {
                c.descaddr = static_cast<u16>((c.descaddr & 0xFF00U) | value);
            } else if (cd.descaddr_address != 0U && address == static_cast<u16>(cd.descaddr_address + 1U)) {
                c.descaddr = static_cast<u16>((c.descaddr & 0x00FFU) | (static_cast<u16>(value) << 8U));
            } else if (cd.trigsrc_address != 0U && address == cd.trigsrc_address) {
                c.trigsrc = value;
            } else if (cd.intctrl_address != 0U && address == cd.intctrl_address) {
                c.intctrl = value;
            } else if (cd.intflags_address != 0U && address == cd.intflags_address) {
                c.intflags &= static_cast<u8>(~value);
                sync_global_intflags();
            }
        }
    }
}

bool Dma::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if (desc_.xmega_layout) {
        // XMEGA DMA_CHx.CTRLB: bit4=TRNIF, bit5=ERRIF, [1:0]=TRNINTLVL, [3:2]=ERRINTLVL
        for (u8 lvl = 3U; lvl >= 1U; --lvl) {
            for (u8 i = 0; i < desc_.channel_count; ++i) {
                const u8 vec = (desc_.channels[i].vector_index != 0xFFU)
                    ? desc_.channels[i].vector_index
                    : desc_.vector_index;
                if (vec == 0xFFU) continue;
                const u8 ctrlb = channels_[i].ctrlb;
                const u8 trn_lvl = static_cast<u8>(ctrlb & 0x03U);
                const u8 err_lvl = static_cast<u8>((ctrlb >> 2U) & 0x03U);
                if (trn_lvl == lvl && (ctrlb & 0x10U) != 0U) {
                    request.vector_index = vec;
                    request.priority = lvl;
                    return true;
                }
                if (err_lvl == lvl && (ctrlb & 0x20U) != 0U) {
                    request.vector_index = vec;
                    request.priority = lvl;
                    return true;
                }
            }
        }
        return false;
    }
    if (desc_.vector_index == 0xFFU) return false;
    for (u8 i = 0; i < desc_.channel_count; ++i) {
        if ((channels_[i].intflags & channels_[i].intctrl & 0x03U) != 0U) {
            request.vector_index = desc_.vector_index;
            return true;
        }
    }
    return false;
}

bool Dma::consume_interrupt_request(InterruptRequest& request) noexcept {
    return pending_interrupt_request(request);
}

void Dma::set_event_system(EventSystem* evsys) noexcept {
    evsys_ = evsys;
    if (evsys_) {
        for (u8 i = 0; i < 128; ++i) {
            evsys_->register_generator_callback(i, [this, i](bool level) {
                if (level) this->on_trigger(i);
            });
        }

        u16 user_base = evsys_->users_base();
        if (user_base != 0) {
            for (u8 i = 0; i < desc_.channel_count; ++i) {
                u16 user_addr = desc_.channels[i].user_event_address;
                if (user_addr >= user_base) {
                    u8 user_idx = static_cast<u8>(user_addr - user_base);
                    evsys_->register_user_callback(user_idx, [this, i](bool level) {
                        if (level && is_enabled() && channel_enabled(channels_[i].ctrla)) {
                            channels_[i].pending_trigger = true;
                        }
                    });
                }
            }
        }
    }
}

void Dma::on_trigger(u8 trigger_id) noexcept {
    if (!is_enabled()) return;

    for (u8 i = 0; i < desc_.channel_count; ++i) {
        if (channels_[i].trigsrc == trigger_id && channel_enabled(channels_[i].ctrla)) {
            channels_[i].pending_trigger = true;
        }
    }
}

} // namespace vioavr::core