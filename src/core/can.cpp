#include "vioavr/core/can.hpp"
#include "vioavr/core/memory_bus.hpp"
#include <algorithm>

namespace vioavr::core {

CanBus::CanBus(std::string_view name, const CanDescriptor& descriptor) noexcept
    : name_(name), desc_(descriptor)
{
    mobs_.resize(desc_.mob_count);
    
    // Memory mapping for CAN peripheral
    // Registers are usually clustered, so we add a range for the whole block
    // Find min and max addresses from the descriptor
    u16 min_addr = 0xFFFFU;
    u16 max_addr = 0U;
    
    auto update_range = [&](u16 addr) {
        if (addr != 0) {
            min_addr = std::min(min_addr, addr);
            max_addr = std::max(max_addr, addr);
        }
    };
    
    update_range(desc_.cangcon_address);
    update_range(desc_.cangsta_address);
    update_range(desc_.cangit_address);
    update_range(desc_.cangie_address);
    update_range(desc_.canen1_address);
    update_range(desc_.canen2_address);
    update_range(desc_.canie1_address);
    update_range(desc_.canie2_address);
    update_range(desc_.cansit1_address);
    update_range(desc_.cansit2_address);
    update_range(desc_.canbt1_address);
    update_range(desc_.canbt2_address);
    update_range(desc_.canbt3_address);
    update_range(desc_.cantcon_address);
    update_range(desc_.cantim_address);
    update_range(desc_.canttc_address);
    update_range(desc_.cantec_address);
    update_range(desc_.canrec_address);
    update_range(desc_.canhpmob_address);
    update_range(desc_.canpage_address);
    update_range(desc_.canstmob_address);
    update_range(desc_.cancdmob_address);
    update_range(desc_.canidt_address);
    update_range(desc_.canidm_address);
    update_range(desc_.canstm_address);
    update_range(desc_.canmsg_address);
    
    // Add extra 3 for CANIDT/M if they are bases
    max_addr = std::max(max_addr, static_cast<u16>(desc_.canidt_address + 3U));
    max_addr = std::max(max_addr, static_cast<u16>(desc_.canidm_address + 3U));
    
    ranges_.push_back({min_addr, max_addr});
}

std::string_view CanBus::name() const noexcept { return name_; }
std::span<const AddressRange> CanBus::mapped_ranges() const noexcept { return ranges_; }

void CanBus::reset() noexcept {
    cangcon_ = 0;
    cangsta_ = 0x00U;
    cangit_ = 0;
    cangie_ = 0;
    canen1_ = 0;
    canen2_ = 0;
    canie1_ = 0;
    canie2_ = 0;
    cansit1_ = 0;
    cansit2_ = 0;
    canbt1_ = 0;
    canbt2_ = 0;
    canbt3_ = 0;
    cantcon_ = 0;
    cantim_ = 0;
    canttc_ = 0;
    cantec_ = 0;
    canrec_ = 0;
    canhpmob_ = 0;
    canpage_ = 0;
    
    tx_wait_cycles_ = 0;
    current_tx_mob_ = -1;
    boff_recovery_bits_ = 0U;
    boff_bit_cycles_ = 0U;
    
    for (auto& mob : mobs_) {
        mob.canstmob = 0;
        mob.cancdmob = 0;
        mob.canstm = 0;
        std::fill(mob.data.begin(), mob.data.end(), 0);
    }
}

void CanBus::tick(u64 elapsed_cycles) noexcept {
    if (power_reduction_enabled()) return;

    if (cangsta_ & 0x02U) { // BOFF: recover after 128 * 11 recessive bit times
        const u64 cycles_per_bit = std::max<u64>(1U, compute_cycles_per_bit());
        boff_bit_cycles_ += elapsed_cycles;
        while (boff_bit_cycles_ >= cycles_per_bit) {
            boff_bit_cycles_ -= cycles_per_bit;
            if (++boff_recovery_bits_ >= 128U * 11U) {
                boff_recovery_bits_ = 0U;
                boff_bit_cycles_ = 0U;
                cantec_ = 0U;
                canrec_ = 0U;
                cangcon_ |= 0x02U; // Re-enable ENASTB after 128x11 recessive bits
                cangsta_ &= ~0x03U; // Clear BOFF & ERRP
                evaluate_error_state();
                evaluate_interrupts();
                break;
            }
        }
        return;
    }

    // Basic timer logic
    if (cangcon_ & 0x02U) { // ENA
        // AT90CAN128 datasheet Section 19.10.2: t_CANTIM = 8 * (CANTCON + 1) * T_clkio
        const u32 cycles_per_tim = 8U * (static_cast<u32>(cantcon_) + 1U);

        timer_prescaler_cycles_ += static_cast<u32>(elapsed_cycles);
        while (timer_prescaler_cycles_ >= cycles_per_tim) {
            timer_prescaler_cycles_ -= cycles_per_tim;
            cantim_++;
            if (cantim_ == 0) {
                cangit_ |= 0x20U; // OVRTIM (bit 5)
                evaluate_interrupts();
            }
        }

        // Transmission logic
        if (current_tx_mob_ == -1) {
            find_high_priority_mob();
        }

        if (current_tx_mob_ != -1) {
            if (tx_wait_cycles_ > elapsed_cycles) {
                tx_wait_cycles_ -= elapsed_cycles;
            } else {
                // Tx Complete
                auto& mob = mobs_[current_tx_mob_];
                mob.canstmob |= 0x40U; // TXOK
                
                // Decrement TEC on successful transmission
                if (cantec_ > 0) cantec_--;
                
                // Clear conmob only (bits 7:6)
                mob.cancdmob &= 0x3FU;
                // CANEN is NOT cleared on TX complete — only firmware write to CONMOB changes it

                current_tx_mob_ = -1;
                tx_wait_cycles_ = 0;
                evaluate_error_state();
                evaluate_interrupts();
                find_high_priority_mob();
            }
        }
    }
}

u8 CanBus::read(u16 address) noexcept {
    if (address == desc_.cangcon_address) return cangcon_;
    if (address == desc_.cangsta_address) return cangsta_;
    if (address == desc_.cangit_address) return cangit_;
    if (address == desc_.cangie_address) return cangie_;
    if (address == desc_.canen1_address) return canen1_;
    if (address == desc_.canen2_address) return canen2_;
    if (address == desc_.canie1_address) return canie1_;
    if (address == desc_.canie2_address) return canie2_;
    if (address == desc_.cansit1_address) return cansit1_;
    if (address == desc_.cansit2_address) return cansit2_;
    if (address == desc_.canbt1_address) return canbt1_;
    if (address == desc_.canbt2_address) return canbt2_;
    if (address == desc_.canbt3_address) return canbt3_;
    if (address == desc_.cantcon_address) return cantcon_;
    
    // 16-bit Timer read logic (standard AVR temp register pattern)
    if (address == desc_.cantim_address) {
        timer_temp_ = static_cast<u8>(cantim_ >> 8U);
        return static_cast<u8>(cantim_ & 0xFFU);
    }
    if (address == desc_.cantim_address + 1) return timer_temp_;
    
    if (address == desc_.canttc_address) {
        timer_temp_ = static_cast<u8>(canttc_ >> 8U);
        return static_cast<u8>(canttc_ & 0xFFU);
    }
    if (address == desc_.canttc_address + 1) return timer_temp_;

    if (address == desc_.cantec_address) return cantec_;
    if (address == desc_.canrec_address) return canrec_;
    if (address == desc_.canhpmob_address) return canhpmob_;
    if (address == desc_.canpage_address) return canpage_;
    
    // Paged access
    u8 current_mob_idx = (canpage_ >> 4U);
    if (current_mob_idx < mobs_.size()) {
        auto& mob = mobs_[current_mob_idx];
        if (address == desc_.canstmob_address) return mob.canstmob;
        if (address == desc_.cancdmob_address) return mob.cancdmob;
        if (address >= desc_.canidt_address && address < desc_.canidt_address + 4U) {
            return mob.canidtags[address - desc_.canidt_address];
        }
        if (address >= desc_.canidm_address && address < desc_.canidm_address + 4U) {
            return mob.canidmasks[address - desc_.canidm_address];
        }
        if (address == desc_.canstm_address) {
            timer_temp_ = static_cast<u8>(mob.canstm >> 8U);
            return static_cast<u8>(mob.canstm & 0xFFU);
        }
        if (address == desc_.canstm_address + 1) return timer_temp_;

        if (address == desc_.canmsg_address) {
            u8 data_idx = (canpage_ & 0x07U);
            u8 val = mob.data[data_idx];
            // Auto-increment INDX bit if AINC is 0 (AINC=0 means auto-increment!)
            if (!(canpage_ & 0x08U)) {
                canpage_ = (canpage_ & 0xF8U) | ((data_idx + 1U) & 0x07U);
            }
            return val;
        }
    }
    
    return 0U;
}

void CanBus::write(u16 address, u8 value) noexcept {
    if (address == desc_.cangcon_address) {
        bool swres = (value & 0x01U) != 0U;
        if (swres) {
            reset(); // SWRES
            evaluate_interrupts();
        }
        cangcon_ = static_cast<u8>(value & ~0x01U);
        evaluate_error_state();
    } else if (address == desc_.cangie_address) {
        cangie_ = value;
        evaluate_interrupts();
    } else if (address == desc_.canie1_address) {
        canie1_ = value;
        evaluate_interrupts();
    } else if (address == desc_.canie2_address) {
        canie2_ = value;
        evaluate_interrupts();
    } else if (address == desc_.canbt1_address) {
        canbt1_ = value;
    } else if (address == desc_.canbt2_address) {
        canbt2_ = value;
    } else if (address == desc_.canbt3_address) {
        canbt3_ = value;
    } else if (address == desc_.canpage_address) {
        canpage_ = value;
    } else if (address == desc_.cangit_address) {
        // CANGIT bits [6:0] are cleared by writing 1; CANIT (bit 7) is read-only
        cangit_ &= static_cast<u8>(~(value & 0x7FU));
        evaluate_interrupts();
    } else if (address == desc_.cantcon_address) {
        cantcon_ = value;
    }
    
    // Paged access
    u8 current_mob_idx = (canpage_ >> 4U);
    if (current_mob_idx < mobs_.size()) {
        auto& mob = mobs_[current_mob_idx];
        if (address == desc_.canstmob_address) {
            // CANSTMOB bits are cleared by writing 0! (Standard CAN protocol)
            mob.canstmob &= value;
            evaluate_interrupts();
        }
        else if (address == desc_.cancdmob_address) {
            mob.cancdmob = value;
            // Update CANEN
            u8 conmob = (value >> 6U);
            if (conmob != 0x00U) {
                if (current_mob_idx < 8) canen2_ |= (1 << current_mob_idx);
                else canen1_ |= (1 << (current_mob_idx - 8));
            } else {
                if (current_mob_idx < 8) canen2_ &= ~(1 << current_mob_idx);
                else canen1_ &= ~(1 << (current_mob_idx - 8));
                if (static_cast<int>(current_mob_idx) == current_tx_mob_) {
                    current_tx_mob_ = -1;
                    tx_wait_cycles_ = 0U;
                }
            }

            if (conmob == 0x01U) { // Transmit
                find_high_priority_mob();
            }
        }
        else if (address >= desc_.canidt_address && address < desc_.canidt_address + 4U) {
            mob.canidtags[address - desc_.canidt_address] = value;
        }
        else if (address >= desc_.canidm_address && address < desc_.canidm_address + 4U) {
            mob.canidmasks[address - desc_.canidm_address] = value;
        }
        else if (address == desc_.canmsg_address) {
            u8 data_idx = (canpage_ & 0x07U);
            mob.data[data_idx] = value;
            if (!(canpage_ & 0x08U)) {
                canpage_ = (canpage_ & 0xF8U) | ((data_idx + 1U) & 0x07U);
            }
        }
    }
}

void CanBus::evaluate_interrupts() noexcept {
    bool it_pending = false;
    cansit1_ = 0;
    cansit2_ = 0;

    for (size_t i = 0; i < mobs_.size(); ++i) {
        const u8 st = mobs_[i].canstmob;
        if (st & 0xFFU) {
            bool enabled = false;
            if (i < 8) {
                cansit2_ |= static_cast<u8>(1U << i);
                if (canie2_ & (1U << i)) enabled = true;
            } else {
                cansit1_ |= static_cast<u8>(1U << (i - 8));
                if (canie1_ & (1U << (i - 8))) enabled = true;
            }
            if (enabled) {
                if (((st & 0x40U) && (cangie_ & 0x10U)) || // TXOK -> ENTX
                    ((st & 0x20U) && (cangie_ & 0x20U)) || // RXOK -> ENRX
                    ((st & 0x1FU) && (cangie_ & 0x08U))) { // BERR/SERR/CERR/FERR/AERR -> ENERR
                    it_pending = true;
                }
            }
        }
    }

    if (((cangit_ & 0x40U) && (cangie_ & 0x40U)) || // BOFFIT -> ENBOFF
        ((cangit_ & 0x20U) && (cangie_ & 0x01U)) || // OVRTIM -> ENOVRT
        ((cangit_ & 0x10U) && (cangie_ & 0x04U)) || // BXOK   -> ENBX
        ((cangit_ & 0x0FU) && (cangie_ & 0x02U))) { // SERG/CERG/FERG/AERG -> ENERG
        it_pending = true;
    }

    if (it_pending) {
        cangit_ |= 0x80U; // Read-only CANIT mirror
    } else {
        cangit_ &= ~0x80U;
    }
    canit_pending_ = it_pending && ((cangie_ & 0x80U) != 0U);
}

bool CanBus::pending_interrupt_request(InterruptRequest& request) const noexcept {
    if (canit_pending_) {
        request.vector_index = desc_.canit_vector_index;
        return true;
    }
    return false;
}

bool CanBus::consume_interrupt_request(InterruptRequest& request) noexcept {
    return pending_interrupt_request(request);
}

void CanBus::evaluate_error_state() noexcept {
    const bool was_boff = (cangsta_ & 0x02U) != 0U;
    cangsta_ &= ~0x07U; // Clear ENFG (bit 2), BOFF (bit 1), ERRP (bit 0)
    if (cantec_ >= 255U) {
        cangsta_ |= 0x02U; // BOFF (bit 1)
        cangcon_ &= ~0x02U; // Disable CAN (bus off)
        if (!was_boff) {
            cangit_ |= 0x40U; // BOFFIT (bit 6)
        }
    } else {
        if (cangcon_ & 0x02U) {
            cangsta_ |= 0x04U; // ENFG (bit 2)
        }
        if (cantec_ >= 128U || canrec_ >= 128U) {
            cangsta_ |= 0x01U; // ERRP (bit 0)
        }
    }
}

void CanBus::find_high_priority_mob() noexcept {
    int best_idx = -1;
    u32 best_id = 0xFFFFFFFFU;

    for (size_t i = 0; i < mobs_.size(); ++i) {
        auto& mob = mobs_[i];
        if ((mob.cancdmob >> 6U) == 0x01U) { // Transmit
            u32 id = 0;
            if (mob.cancdmob & 0x10U) { // IDE
                id = (static_cast<u32>(mob.canidtags[3]) << 21U) |
                     (static_cast<u32>(mob.canidtags[2]) << 13U) |
                     (static_cast<u32>(mob.canidtags[1]) << 5U) |
                     (static_cast<u32>(mob.canidtags[0] >> 3U));
            } else {
                // Standard 11-bit: CANIDT3[7:0]=ID10:ID3, CANIDT2[7:5]=ID2:ID0
                id = (static_cast<u32>(mob.canidtags[3]) << 3U) |
                     (static_cast<u32>(mob.canidtags[2]) >> 5U);
            }
            if (id < best_id) {
                best_id = id;
                best_idx = static_cast<int>(i);
            }
        }
    }

    if (best_idx != -1) {
        canhpmob_ = (best_idx << 4);
        if (current_tx_mob_ == -1) {
            current_tx_mob_ = best_idx;
            auto& mob = mobs_[best_idx];
            u8 dlc = mob.cancdmob & 0x0FU;
            bool ext_id = (mob.cancdmob & 0x10U) != 0;
            tx_wait_cycles_ = static_cast<u64>(compute_cycles_per_bit()) * static_cast<u64>(compute_frame_bits(dlc, ext_id));
        }
    } else {
        canhpmob_ = 0;
    }
}

void CanBus::receive_message(const CanMessage& msg) noexcept {
    // 1. Check if CAN is enabled
    if (!(cangcon_ & 0x02U)) return; // ENA

    // 2. Iterate through MObs to find a match (Priority: lowest index first)
    for (size_t i = 0; i < mobs_.size(); ++i) {
        auto& mob = mobs_[i];
        u8 conmob = (mob.cancdmob >> 6U);
        
        // Mode must be Receiver (10) or Frame Listen (11)
        if (conmob != 0x02U && conmob != 0x03U) continue;

        // Check IDE consistency only when IDEMSK (CANIDM4 bit 0) is set
        const bool idemsk = (mob.canidmasks[0] & 0x01U) != 0U;
        const bool mob_ide = (mob.cancdmob & 0x10U) != 0U; // IDE
        if (idemsk && mob_ide != msg.ide) continue;

        // Check RTR consistency when RTRMSK (CANIDM4 bit 2) is set
        const bool rtrmsk = (mob.canidmasks[0] & 0x04U) != 0U;
        const bool mob_rtr = (mob.canidtags[0] & 0x04U) != 0U; // RTRTAG
        if (rtrmsk && mob_rtr != msg.rtr) continue;

        // ID Comparison
        bool match = true;
        if (msg.ide) {
            u32 mob_id = (static_cast<u32>(mob.canidtags[3]) << 21U) |
                         (static_cast<u32>(mob.canidtags[2]) << 13U) |
                         (static_cast<u32>(mob.canidtags[1]) << 5U) |
                         (static_cast<u32>(mob.canidtags[0] >> 3U));
            
            u32 mob_mask = (static_cast<u32>(mob.canidmasks[3]) << 21U) |
                           (static_cast<u32>(mob.canidmasks[2]) << 13U) |
                           (static_cast<u32>(mob.canidmasks[1]) << 5U) |
                           (static_cast<u32>(mob.canidmasks[0] >> 3U));
            
            if ((msg.id & mob_mask) != (mob_id & mob_mask)) match = false;
        } else {
            // Standard 11-bit: CANIDT3[7:0]=ID10:ID3, CANIDT2[7:5]=ID2:ID0
            u32 mob_id = (static_cast<u32>(mob.canidtags[3]) << 3U) |
                         (static_cast<u32>(mob.canidtags[2]) >> 5U);
            
            u32 mob_mask = (static_cast<u32>(mob.canidmasks[3]) << 3U) |
                           (static_cast<u32>(mob.canidmasks[2]) >> 5U);
            
            if ((msg.id & mob_mask) != (mob_id & mob_mask)) match = false;
        }

        if (match) {
            // Check if MOb already has unread message — drop without setting timer overrun (OVRTIM)
            if ((mob.canstmob & 0x20U) != 0) {
                continue;
            }
            // MOb Match found!
            size_t mob_dlc = (mob.cancdmob & 0x0FU);
            size_t rx_dlc = msg.data.size();
            for (size_t d = 0; d < std::min<size_t>(rx_dlc, 8); ++d) {
                mob.data[d] = msg.data[d];
            }
            
            mob.canstmob |= 0x20U; // RXOK
            if (rx_dlc != mob_dlc) mob.canstmob |= 0x80U; // DLCW

            // Decrement REC on successful reception
            if (canrec_ > 0) canrec_--;
            
            // Clear conmob (bits 7:6) — CANEN is NOT changed by HW on reception
            mob.cancdmob &= 0x3FU;
            
            evaluate_error_state();
            evaluate_interrupts();
            find_high_priority_mob();
            return;
        }
    }
}

void CanBus::inject_message(const CanMessage& msg) noexcept {
    receive_message(msg);
}

void CanBus::simulate_bus_error() noexcept {
    cantec_ = static_cast<u16>(std::min<u32>(static_cast<u32>(cantec_) + 8U, 255U));
    evaluate_error_state();
    evaluate_interrupts();
}

u32 CanBus::compute_cycles_per_bit() const noexcept {
    u32 brp = (canbt1_ >> 1U) & 0x3FU;
    u32 prop_seg = ((canbt2_ >> 1U) & 0x07U) + 1U;
    u32 phase_seg1 = ((canbt3_ >> 1U) & 0x07U) + 1U;
    u32 phase_seg2 = ((canbt3_ >> 4U) & 0x07U) + 1U;
    u32 total_tqs = 1U + prop_seg + phase_seg1 + phase_seg2;
    return (brp + 1U) * total_tqs;
}

u32 CanBus::compute_frame_bits(u8 dlc, bool ext_id) const noexcept {
    const u8 clamped_dlc = std::min<u8>(dlc, 8U);
    u32 overhead = 1 + 11 + 1 + 1 + 1 + 4; // SOF + ID + RTR + IDE + r0 + DLC
    if (ext_id) overhead += 18;
    u32 data_bits = 8 * clamped_dlc;
    u32 stuffable = overhead + data_bits + 15; // CRC included in stuffing
    u32 stuffing = stuffable / 5;
    return stuffable + stuffing + 1 + 1 + 1 + 7 + 3; // CRC delim + ACK slot + ACK delim + EOF + IFS
}

bool CanBus::power_reduction_enabled() const noexcept {
    if (!bus_ || desc_.pr_address == 0U || desc_.pr_bit == 0xFFU) return false;
    return (bus_->read_data(desc_.pr_address) & (1U << desc_.pr_bit)) != 0;
}

} // namespace vioavr::core
