#pragma once
#include "vioavr/core/types.hpp"
#include "vioavr/core/device.hpp"
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/logger.hpp"
#include <map>
#include <array>
#include <cstdio>

namespace vioavr::core {

class IRoutingObserver {
public:
    virtual ~IRoutingObserver() = default;
    virtual void on_routing_changed() noexcept = 0;
};

class PortMux : public IoPeripheral {
public:
    explicit PortMux(const PortMuxDescriptor& desc) : desc_(desc) {
        size_t ri = 0;
        auto add_range = [&](u16 addr) {
            if (addr != 0 && ri < ranges_.size()) ranges_[ri++] = {addr, addr};
        };
        add_range(desc_.tcaroutea_address);
        add_range(desc_.tcbroutea_address);
        add_range(desc_.usartroutea_address);
        add_range(desc_.twispiroutea_address);
        add_range(desc_.evoutroutea_address);
        add_range(desc_.cclroutea_address);
        add_range(desc_.acroutea_address);
        add_range(desc_.tcdroutea_address);
        add_range(desc_.tceroutea_address);
        add_range(desc_.spiroutea_address);
        add_range(desc_.twiroutea_address);
        add_range(desc_.usartrouteb_address);
    }

    void set_pin_mux(PinMux* pm) noexcept { 
        pin_mux_ = pm; 
    }

    [[nodiscard]] std::string_view name() const noexcept override { return "PORTMUX"; }

    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override {
        size_t count = 0;
        while (count < ranges_.size() && ranges_[count].begin != 0) count++;
        return {ranges_.data(), count};
    }

    u8 read(u16 address) noexcept override {
        if (desc_.twispiroutea_address != 0 && address == desc_.twispiroutea_address) return twispiroutea_;
        if (desc_.usartroutea_address != 0 && address == desc_.usartroutea_address) return usartroutea_;
        if (desc_.evoutroutea_address != 0 && address == desc_.evoutroutea_address) return evoutroutea_;
        if (desc_.tcaroutea_address != 0 && address == desc_.tcaroutea_address) return tcaroutea_;
        if (desc_.tcbroutea_address != 0 && address == desc_.tcbroutea_address) return tcbroutea_;
        if (desc_.cclroutea_address != 0 && address == desc_.cclroutea_address) return cclroutea_;
        if (desc_.acroutea_address != 0 && address == desc_.acroutea_address) return acroutea_;
        if (desc_.tcdroutea_address != 0 && address == desc_.tcdroutea_address) return tcdroutea_;
        if (desc_.tceroutea_address != 0 && address == desc_.tceroutea_address) return tceroutea_;
        if (desc_.spiroutea_address != 0 && address == desc_.spiroutea_address) return spiroutea_;
        if (desc_.twiroutea_address != 0 && address == desc_.twiroutea_address) return twiroutea_;
        if (desc_.usartrouteb_address != 0 && address == desc_.usartrouteb_address) return usartrouteb_;
        return 0;
    }

    void write(u16 address, u8 value) noexcept override {
        u8 old_tca = tcaroutea_;
        u8 old_tce = tceroutea_;
        u8 old_tcb = tcbroutea_;
        u8 old_usart = usartroutea_;
        u8 old_twispi = twispiroutea_;
        u8 old_evout = evoutroutea_;
        bool ext_changed = false;

        if (desc_.twispiroutea_address != 0 && address == desc_.twispiroutea_address) twispiroutea_ = value;
        else if (desc_.usartroutea_address != 0 && address == desc_.usartroutea_address) usartroutea_ = value;
        else if (desc_.evoutroutea_address != 0 && address == desc_.evoutroutea_address) evoutroutea_ = value;
        else if (desc_.tcaroutea_address != 0 && address == desc_.tcaroutea_address) tcaroutea_ = value;
        else if (desc_.tcbroutea_address != 0 && address == desc_.tcbroutea_address) tcbroutea_ = value;
        else if (desc_.cclroutea_address != 0 && address == desc_.cclroutea_address) { ext_changed = (cclroutea_ != value); cclroutea_ = value; }
        else if (desc_.acroutea_address != 0 && address == desc_.acroutea_address) { ext_changed = (acroutea_ != value); acroutea_ = value; }
        else if (desc_.tcdroutea_address != 0 && address == desc_.tcdroutea_address) { ext_changed = (tcdroutea_ != value); tcdroutea_ = value; }
        else if (desc_.tceroutea_address != 0 && address == desc_.tceroutea_address) { ext_changed = (tceroutea_ != value); tceroutea_ = value; }
        else if (desc_.spiroutea_address != 0 && address == desc_.spiroutea_address) { ext_changed = (spiroutea_ != value); spiroutea_ = value; }
        else if (desc_.twiroutea_address != 0 && address == desc_.twiroutea_address) { ext_changed = (twiroutea_ != value); twiroutea_ = value; }
        else if (desc_.usartrouteb_address != 0 && address == desc_.usartrouteb_address) { ext_changed = (usartrouteb_ != value); usartrouteb_ = value; }

        if (ext_changed || tcaroutea_ != old_tca || tceroutea_ != old_tce || tcbroutea_ != old_tcb || usartroutea_ != old_usart || twispiroutea_ != old_twispi || evoutroutea_ != old_evout) {
             if (pin_mux_) {
                 // Release TCA0 old pins
                 if (tcaroutea_ != old_tca) {
                     u8 old_tca_port = old_tca & 0x07;
                     if (old_tca_port < 6) {
                         for (u8 i = 0; i < 6; ++i) {
                             pin_mux_->release_pin(old_tca_port, desc_.tca_wo_pin_bit[i], PinOwner::timer);
                         }
                     }
                 }
                 // Release TCE0 old pins when tceroutea_ changes (do not release pins still owned by TCA0)
                 if (tceroutea_ != old_tce) {
                     u8 old_tce_port = old_tce & 0x07;
                     if (old_tce_port < 6) {
                         const u8 tca_port = tcaroutea_ & 0x07;
                         for (u8 i = 0; i < 6; ++i) {
                             const bool tce_enabled = (tce0_wo_enabled_mask_ & static_cast<u8>(1U << i)) != 0U;
                             const bool tca_owns_pin = (tca_port == old_tce_port) &&
                                 ((tca0_wo_enabled_mask_ & static_cast<u8>(1U << i)) != 0U);
                             if (tce_enabled && !tca_owns_pin) {
                                 pin_mux_->release_pin(old_tce_port, desc_.tca_wo_pin_bit[i], PinOwner::timer);
                             }
                         }
                     }
                 }

                 // Release TCB old pins
                 auto release_tcb = [&](u8 idx) {
                    u8 old_alt = (old_tcb >> idx) & 0x01;
                    auto [p, b] = get_tcb_pin_for_alt(idx, old_alt);
                    if (p < 6 && b < 8) pin_mux_->release_pin(p, b, PinOwner::timer);
                 };
                 if (tcbroutea_ != old_tcb) {
                     for (u8 i = 0; i < 4; ++i) release_tcb(i);
                 }

                 if (twispiroutea_ != old_twispi) {
                     for (u8 i = 0; i < 2; ++i) {
                         auto release_spi = [&](PeripheralRoute SpiRouteGroup::* member) {
                             auto [p, b] = get_spi_pin_for_route(member, i, old_twispi);
                             if (p < 6 && b < 8) pin_mux_->release_pin(p, b, PinOwner::spi);
                         };
                         release_spi(&SpiRouteGroup::mosi);
                         release_spi(&SpiRouteGroup::miso);
                         release_spi(&SpiRouteGroup::sck);
                         release_spi(&SpiRouteGroup::ss);

                         auto release_twi = [&](PeripheralRoute TwiRouteGroup::* member) {
                             auto [p, b] = get_twi_pin_for_route(member, i, old_twispi);
                             if (p < 6 && b < 8) pin_mux_->release_pin(p, b, PinOwner::twi);
                         };
                         release_twi(&TwiRouteGroup::sda);
                         release_twi(&TwiRouteGroup::scl);
                     }
                 }

                 if (usartroutea_ != old_usart) {
                     for (u8 i = 0; i < 4; ++i) {
                         auto old_txd = get_usart_txd_pin(i, old_usart);
                         auto old_rxd = get_usart_rxd_pin(i, old_usart);
                         if (old_txd.first < 6) pin_mux_->release_pin(old_txd.first, old_txd.second, PinOwner::uart);
                         if (old_rxd.first < 6) pin_mux_->release_pin(old_rxd.first, old_rxd.second, PinOwner::uart);
                     }
                 }

                 if (evoutroutea_ != old_evout) {
                     for (u8 i = 0; i < 4; ++i) {
                         if (evout_claimed_mask_ & (1 << i)) {
                             u8 old_port = (old_evout >> (i * 2)) & 0x03;
                             if (old_port < 6) pin_mux_->release_pin(old_port, i, PinOwner::evout);
                         }
                     }
                     evout_claimed_mask_ = 0;
                 }
             }

             for (auto* observer : observers_) {
                 observer->on_routing_changed();
             }
        }
    }

    void tick(u64) noexcept override {}

    void reset() noexcept override {
        twispiroutea_ = 0;
        usartroutea_ = 0;
        evoutroutea_ = 0;
        evout_claimed_mask_ = 0;
        tca0_wo_enabled_mask_ = 0;
        tce0_wo_enabled_mask_ = 0;
        tcaroutea_ = 0;
        tcbroutea_ = 0;
        cclroutea_ = 0;
        acroutea_ = 0;
        tcdroutea_ = 0;
        tceroutea_ = 0;
        spiroutea_ = 0;
        twiroutea_ = 0;
        usartrouteb_ = 0;
    }

    void register_port(u16 port_addr, u8 port_index) {
        port_addrs_[port_index] = port_addr;
        port_indices_[port_addr] = port_index;
    }

    void add_observer(IRoutingObserver* observer) noexcept {
        if (observer) observers_.push_back(observer);
    }

    void drive_evout(u8 channel, bool level) noexcept {
        if (!pin_mux_ || channel >= 4) return;
        u8 port_idx = (evoutroutea_ >> (channel * 2)) & 0x03;
        if (port_idx >= 6) return;
        u8 pin_bit = channel;
        if (!(evout_claimed_mask_ & (1 << channel))) {
            pin_mux_->claim_pin(port_idx, pin_bit, PinOwner::evout);
            evout_claimed_mask_ |= (1 << channel);
        }
        pin_mux_->update_pin(port_idx, pin_bit, PinOwner::evout, true, level, false);
    }

    void drive_tce0_wo(u8 wo_index, bool level, bool enabled, u8 port_override = 0xFF) noexcept {
        if (!pin_mux_ || wo_index >= 6) return;
        const u8 route_reg = (desc_.tceroutea_address != 0U) ? tceroutea_ : tcaroutea_;
        u8 port_idx = (port_override != 0xFF) ? port_override : (route_reg & 0x07);
        if (port_idx >= 6) return;
        u8 pin_bit = (wo_index < 6) ? desc_.tca_wo_pin_bit[wo_index] : wo_index;

        if (enabled) {
            tce0_wo_enabled_mask_ |= static_cast<u8>(1U << wo_index);
            pin_mux_->claim_pin(port_idx, pin_bit, PinOwner::timer);
            pin_mux_->update_pin(port_idx, pin_bit, PinOwner::timer, true, level, false);
        } else {
            tce0_wo_enabled_mask_ &= static_cast<u8>(~(1U << wo_index));
            bool shared = false;
            for (u8 i = 0; i < 6; ++i) {
                if (((tce0_wo_enabled_mask_ | tca0_wo_enabled_mask_) & (1U << i)) && desc_.tca_wo_pin_bit[i] == pin_bit) {
                    shared = true;
                    break;
                }
            }
            if (!shared) {
                pin_mux_->release_pin(port_idx, pin_bit, PinOwner::timer);
            }
        }
    }

    void drive_tca0_wo(u8 wo_index, bool level, bool enabled, u8 port_override = 0xFF) noexcept {
        if (!pin_mux_ || wo_index >= 6) return;
        u8 port_idx = (port_override != 0xFF) ? port_override : (tcaroutea_ & 0x07);
        if (port_idx >= 6) return;
        u8 pin_bit = (wo_index < 6) ? desc_.tca_wo_pin_bit[wo_index] : wo_index;

        if (enabled) {
            tca0_wo_enabled_mask_ |= static_cast<u8>(1U << wo_index);
            pin_mux_->claim_pin(port_idx, pin_bit, PinOwner::timer);
            pin_mux_->update_pin(port_idx, pin_bit, PinOwner::timer, true, level, false);
        } else {
            tca0_wo_enabled_mask_ &= static_cast<u8>(~(1U << wo_index));
            bool shared = false;
            for (u8 i = 0; i < 6; ++i) {
                if ((tca0_wo_enabled_mask_ & (1U << i)) && desc_.tca_wo_pin_bit[i] == pin_bit) {
                    shared = true;
                    break;
                }
            }
            if (!shared) {
                pin_mux_->release_pin(port_idx, pin_bit, PinOwner::timer);
            }
        }
    }

    /// Drive AWEX DH (drive-high) and DL (drive-low) complementary outputs to port pins
    /// Standard XMEGA DH/DL pin mapping: DHn on pins {4,6,2,0}, DLn on pins {5,7,3,1}
    void drive_awex_dh_dl(u8 channel, bool dh_level, bool dl_level, bool enabled, u8 port_override = 0xFF) noexcept {
        if (!pin_mux_ || channel >= 4) return;
        u8 port_idx = (port_override != 0xFF) ? port_override : (tcaroutea_ & 0x07);
        if (port_idx >= 6) return;
        static constexpr u8 DH_PIN_BITS[4] = {4, 6, 2, 0};
        static constexpr u8 DL_PIN_BITS[4] = {5, 7, 3, 1};

        u8 dh_bit = DH_PIN_BITS[channel];
        u8 dl_bit = DL_PIN_BITS[channel];

        if (enabled) {
            pin_mux_->claim_pin(port_idx, dh_bit, PinOwner::timer);
            pin_mux_->update_pin(port_idx, dh_bit, PinOwner::timer, true, dh_level, false);
            pin_mux_->claim_pin(port_idx, dl_bit, PinOwner::timer);
            pin_mux_->update_pin(port_idx, dl_bit, PinOwner::timer, true, dl_level, false);
        } else {
            pin_mux_->release_pin(port_idx, dh_bit, PinOwner::timer);
            pin_mux_->release_pin(port_idx, dl_bit, PinOwner::timer);
        }
    }

    [[nodiscard]] bool has_tc_routing() const noexcept { return desc_.tcaroutea_address != 0; }
    [[nodiscard]] bool usart_tx_is_routable(u8 usart_index) const noexcept {
        if (usart_index >= 4) return false;
        u8 val = (usartroutea_ >> (usart_index * 2)) & 0x03;
        u16 addr = desc_.usart[usart_index].txd.pin_addr[val];
        return addr != 0;
    }

    [[nodiscard]] bool usart_rx_is_routable(u8 usart_index) const noexcept {
        if (usart_index >= 4) return false;
        u8 val = (usartroutea_ >> (usart_index * 2)) & 0x03;
        u16 addr = desc_.usart[usart_index].rxd.pin_addr[val];
        return addr != 0;
    }

    void drive_usart_tx(u8 usart_index, PinLevel level, bool enabled = true) noexcept {
        if (!pin_mux_ || usart_index >= 4) return;
        auto [port_idx, pin_idx] = get_usart_txd_pin(usart_index, usartroutea_);
        if (port_idx >= 6) return;

        if (enabled) {
            pin_mux_->claim_pin(port_idx, pin_idx, PinOwner::uart);
            pin_mux_->update_pin(port_idx, pin_idx, PinOwner::uart, true, level == PinLevel::high, false);
        } else {
            pin_mux_->release_pin(port_idx, pin_idx, PinOwner::uart);
        }
    }

    [[nodiscard]] PinLevel get_usart_rx_level(u8 usart_index) const noexcept {
        if (!pin_mux_ || usart_index >= 4) return PinLevel::high;
        auto [port_idx, pin_idx] = get_usart_rxd_pin(usart_index, usartroutea_);
        if (port_idx >= 6) return PinLevel::high;
        return pin_mux_->get_state(port_idx, pin_idx).drive_level ? PinLevel::high : PinLevel::low;
    }

    void drive_tcb_wo(u8 tcb_index, bool level, bool enabled) noexcept {
        if (!pin_mux_ || tcb_index >= 4) return;
        auto [port_idx, pin_idx] = get_tcb_pin(tcb_index);
        
        if (enabled) {
            pin_mux_->claim_pin(port_idx, pin_idx, PinOwner::timer);
            pin_mux_->update_pin(port_idx, pin_idx, PinOwner::timer, true, level, false);
        } else {
            pin_mux_->release_pin(port_idx, pin_idx, PinOwner::timer);
        }
    }

    void drive_spi_mosi(u8 spi_index, PinLevel level, bool enabled = true) noexcept {
        if (!pin_mux_ || spi_index >= 2) return;
        auto [port_idx, pin_idx] = get_spi_pin(&SpiRouteGroup::mosi, spi_index);
        if (port_idx >= 6) return;
        if (enabled) {
            pin_mux_->claim_pin(port_idx, pin_idx, PinOwner::spi);
            pin_mux_->update_pin(port_idx, pin_idx, PinOwner::spi, true, level == PinLevel::high, false);
        } else {
            pin_mux_->release_pin(port_idx, pin_idx, PinOwner::spi);
        }
    }

    void drive_spi_sck(u8 spi_index, PinLevel level, bool enabled = true) noexcept {
        if (!pin_mux_ || spi_index >= 2) return;
        auto [port_idx, pin_idx] = get_spi_pin(&SpiRouteGroup::sck, spi_index);
        if (port_idx >= 6) return;
        if (enabled) {
            pin_mux_->claim_pin(port_idx, pin_idx, PinOwner::spi);
            pin_mux_->update_pin(port_idx, pin_idx, PinOwner::spi, true, level == PinLevel::high, false);
        } else {
            pin_mux_->release_pin(port_idx, pin_idx, PinOwner::spi);
        }
    }

    void drive_spi_ss(u8 spi_index, PinLevel level, bool enabled = true) noexcept {
        if (!pin_mux_ || spi_index >= 2) return;
        auto [port_idx, pin_idx] = get_spi_pin(&SpiRouteGroup::ss, spi_index);
        if (port_idx >= 6) return;
        if (enabled) {
            pin_mux_->claim_pin(port_idx, pin_idx, PinOwner::spi);
            pin_mux_->update_pin(port_idx, pin_idx, PinOwner::spi, true, level == PinLevel::high, false);
        } else {
            pin_mux_->release_pin(port_idx, pin_idx, PinOwner::spi);
        }
    }

    void drive_spi_miso(u8 spi_index, PinLevel level, bool enabled = true) noexcept {
        if (!pin_mux_ || spi_index >= 2) return;
        auto [port_idx, pin_idx] = get_spi_pin(&SpiRouteGroup::miso, spi_index);
        if (port_idx >= 6) return;
        if (enabled) {
            pin_mux_->claim_pin(port_idx, pin_idx, PinOwner::spi);
            pin_mux_->update_pin(port_idx, pin_idx, PinOwner::spi, true, level == PinLevel::high, false);
        } else {
            pin_mux_->release_pin(port_idx, pin_idx, PinOwner::spi);
        }
    }

    [[nodiscard]] PinLevel get_spi_miso_level(u8 spi_index) const noexcept {
        if (!pin_mux_ || spi_index >= 2) return PinLevel::high;
        auto [port_idx, pin_idx] = get_spi_pin(&SpiRouteGroup::miso, spi_index);
        if (port_idx >= 6) return PinLevel::high;
        return pin_mux_->get_state(port_idx, pin_idx).drive_level ? PinLevel::high : PinLevel::low;
    }

    [[nodiscard]] PinLevel get_spi_mosi_level(u8 spi_index) const noexcept {
        if (!pin_mux_ || spi_index >= 2) return PinLevel::high;
        auto [port_idx, pin_idx] = get_spi_pin(&SpiRouteGroup::mosi, spi_index);
        if (port_idx >= 6) return PinLevel::high;
        return pin_mux_->get_state(port_idx, pin_idx).drive_level ? PinLevel::high : PinLevel::low;
    }

    [[nodiscard]] PinLevel get_spi_sck_level(u8 spi_index) const noexcept {
        if (!pin_mux_ || spi_index >= 2) return PinLevel::low;
        auto [port_idx, pin_idx] = get_spi_pin(&SpiRouteGroup::sck, spi_index);
        if (port_idx >= 6) return PinLevel::low;
        return pin_mux_->get_state(port_idx, pin_idx).drive_level ? PinLevel::high : PinLevel::low;
    }

    [[nodiscard]] PinLevel get_spi_ss_level(u8 spi_index) const noexcept {
        if (!pin_mux_ || spi_index >= 2) return PinLevel::high;
        auto [port_idx, pin_idx] = get_spi_pin(&SpiRouteGroup::ss, spi_index);
        if (port_idx >= 6) return PinLevel::high;
        return pin_mux_->get_state(port_idx, pin_idx).drive_level ? PinLevel::high : PinLevel::low;
    }

    void drive_twi_sda(u8 twi_index, PinLevel level, bool enabled = true) noexcept {
        if (!pin_mux_ || twi_index >= 2) return;
        auto [port_idx, pin_idx] = get_twi_pin(&TwiRouteGroup::sda, twi_index);
        if (port_idx >= 6) return;
        if (enabled) {
            pin_mux_->claim_pin(port_idx, pin_idx, PinOwner::twi);
            pin_mux_->update_pin(port_idx, pin_idx, PinOwner::twi, true, level == PinLevel::high, true, true); // Wired-AND (Open drain)
        } else {
            pin_mux_->release_pin(port_idx, pin_idx, PinOwner::twi);
        }
    }

    void drive_twi_scl(u8 twi_index, PinLevel level, bool enabled = true) noexcept {
        if (!pin_mux_ || twi_index >= 2) return;
        auto [port_idx, pin_idx] = get_twi_pin(&TwiRouteGroup::scl, twi_index);
        if (port_idx >= 6) return;
        if (enabled) {
            pin_mux_->claim_pin(port_idx, pin_idx, PinOwner::twi);
            pin_mux_->update_pin(port_idx, pin_idx, PinOwner::twi, true, level == PinLevel::high, true, true); // Wired-AND
        } else {
            pin_mux_->release_pin(port_idx, pin_idx, PinOwner::twi);
        }
    }

    [[nodiscard]] PinLevel get_twi_sda_level(u8 twi_index) const noexcept {
        if (!pin_mux_ || twi_index >= 2) return PinLevel::high;
        auto [port_idx, pin_idx] = get_twi_pin(&TwiRouteGroup::sda, twi_index);
        if (port_idx >= 6) return PinLevel::high;
        return pin_mux_->get_state(port_idx, pin_idx).drive_level ? PinLevel::high : PinLevel::low;
    }

    [[nodiscard]] PinLevel get_twi_scl_level(u8 twi_index) const noexcept {
        if (!pin_mux_ || twi_index >= 2) return PinLevel::high;
        auto [port_idx, pin_idx] = get_twi_pin(&TwiRouteGroup::scl, twi_index);
        if (port_idx >= 6) return PinLevel::high;
        return pin_mux_->get_state(port_idx, pin_idx).drive_level ? PinLevel::high : PinLevel::low;
    }

private:
    std::pair<u8, u8> get_tcb_pin_for_alt(u8 tcb_index, u8 alt) const noexcept {
        if (tcb_index >= 4 || alt >= 2) return {0xFF, 0xFF};
        const u8 bit = desc_.tcb_pin_bit[tcb_index][alt];
        const u16 addr = desc_.tcb_pin_addr[tcb_index][alt];
        if (bit != 0xFFU && addr != 0) {
            auto it = port_indices_.find(addr);
            if (it != port_indices_.end()) return {it->second, bit};
            return {0xFF, 0xFF};
        }
        // Fallback for ATmega4809 default descriptor layout
        if (tcb_index == 0) return (alt == 0) ? std::make_pair(0, 2) : std::make_pair(5, 4);
        if (tcb_index == 1) return (alt == 0) ? std::make_pair(0, 3) : std::make_pair(5, 5);
        if (tcb_index == 2) return (alt == 0) ? std::make_pair(2, 0) : std::make_pair(1, 4);
        if (tcb_index == 3) return (alt == 0) ? std::make_pair(1, 5) : std::make_pair(2, 1);
        return {0xFF, 0xFF};
    }

    std::pair<u8, u8> get_tcb_pin(u8 tcb_index) const noexcept {
        u8 alt = (tcbroutea_ >> tcb_index) & 0x01;
        return get_tcb_pin_for_alt(tcb_index, alt);
    }

    std::pair<u8, u8> get_spi_pin_for_route(PeripheralRoute SpiRouteGroup::* member, u8 spi_index, u8 route_val) const noexcept {
        if (spi_index >= 2) return {0xFF, 0xFF};
        u8 val = (route_val >> (spi_index * 2)) & 0x03;
        
        const auto& route = (desc_.spi[spi_index].*member);
        u16 addr = route.pin_addr[val];
        u8 bit = route.pin_bit[val];
        
        if (bit == 0xFFU || addr == 0) return {0xFF, 0xFF};
        auto it = port_indices_.find(addr);
        if (it == port_indices_.end()) return {0xFF, 0xFF};
        return {it->second, bit};
    }

    std::pair<u8, u8> get_spi_pin(PeripheralRoute SpiRouteGroup::* member, u8 spi_index) const noexcept {
        return get_spi_pin_for_route(member, spi_index, twispiroutea_);
    }

    std::pair<u8, u8> get_twi_pin_for_route(PeripheralRoute TwiRouteGroup::* member, u8 twi_index, u8 route_val) const noexcept {
        if (twi_index >= 2) return {0xFF, 0xFF};
        u8 val = (route_val >> (twi_index * 2 + 4)) & 0x03;
        
        const auto& route = (desc_.twi[twi_index].*member);
        u16 addr = route.pin_addr[val];
        u8 bit = route.pin_bit[val];
        
        if (bit == 0xFFU || addr == 0) return {0xFF, 0xFF};
        auto it = port_indices_.find(addr);
        if (it == port_indices_.end()) return {0xFF, 0xFF};
        return {it->second, bit};
    }

    std::pair<u8, u8> get_twi_pin(PeripheralRoute TwiRouteGroup::* member, u8 twi_index) const noexcept {
        return get_twi_pin_for_route(member, twi_index, twispiroutea_);
    }

    std::pair<u8, u8> get_usart_txd_pin(u8 usart_index, u8 route) const noexcept {
        if (usart_index >= 4) return {0xFF, 0xFF};
        u8 val = (route >> (usart_index * 2)) & 0x03;
        if (val >= 4) return {0xFF, 0xFF};
        
        u16 addr = desc_.usart[usart_index].txd.pin_addr[val];
        u8 bit = desc_.usart[usart_index].txd.pin_bit[val];
        
        if (bit == 0xFFU || addr == 0) return {0xFF, 0xFF};
        
        auto it = port_indices_.find(addr);
        if (it == port_indices_.end()) return {0xFF, 0xFF};
        return {it->second, bit};
    }

    std::pair<u8, u8> get_usart_rxd_pin(u8 usart_index, u8 route) const noexcept {
        if (usart_index >= 4) return {0xFF, 0xFF};
        u8 val = (route >> (usart_index * 2)) & 0x03;
        if (val >= 4) return {0xFF, 0xFF};
        
        u16 addr = desc_.usart[usart_index].rxd.pin_addr[val];
        u8 bit = desc_.usart[usart_index].rxd.pin_bit[val];
        
        if (bit == 0xFFU || addr == 0) return {0xFF, 0xFF};
        
        auto it = port_indices_.find(addr);
        if (it == port_indices_.end()) return {0xFF, 0xFF};
        return {it->second, bit};
    }

    const PortMuxDescriptor desc_;
    std::array<AddressRange, 13> ranges_ {};
    u8 twispiroutea_{0};
    u8 usartroutea_{0};
    u8 evoutroutea_{0};
    u8 evout_claimed_mask_{0};
    u8 tca0_wo_enabled_mask_{0};
    u8 tce0_wo_enabled_mask_{0};
    u8 tcaroutea_{0};
    u8 tcbroutea_{0};
    u8 cclroutea_{0};
    u8 acroutea_{0};
    u8 tcdroutea_{0};
    u8 tceroutea_{0};
    u8 spiroutea_{0};
    u8 twiroutea_{0};
    u8 usartrouteb_{0};
    PinMux* pin_mux_{nullptr};
    std::map<u8, u16> port_addrs_;
    std::map<u16, u8> port_indices_;
    std::vector<IRoutingObserver*> observers_;
};

} // namespace vioavr::core
