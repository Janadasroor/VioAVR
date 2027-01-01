#include "vioavr/core/viospice.hpp"
#include <cmath>
#include <limits>
#include "vioavr/core/logger.hpp"
#include "vioavr/core/eeprom.hpp"
#include "vioavr/core/timer8.hpp"
#include "vioavr/core/timer16.hpp"
#include "vioavr/core/adc.hpp"
#include "vioavr/core/analog_comparator.hpp"
#include "vioavr/core/uart.hpp"
#include "vioavr/core/uart8x.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/ext_interrupt.hpp"
#include "vioavr/core/pin_change_interrupt.hpp"
#include "vioavr/core/watchdog_timer.hpp"
#include "vioavr/core/spi.hpp"
#include "vioavr/core/twi.hpp"
#include "vioavr/core/can.hpp"
#include "vioavr/core/timer10.hpp"
#include "vioavr/core/xmem.hpp"
#include "vioavr/core/lcd_controller.hpp"
#include "vioavr/core/dac.hpp"
#include "vioavr/core/dac8x.hpp"
#include "vioavr/core/adc8x.hpp"
#include "vioavr/core/adc10b.hpp"
#include "vioavr/core/ac8x.hpp"
#include "vioavr/core/usb.hpp"
#include "vioavr/core/usb8x.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/tca.hpp"
#include "vioavr/core/tcb.hpp"
#include "vioavr/core/tc.hpp"
#include "vioavr/core/awex.hpp"
#include "vioavr/core/rtc.hpp"
#include "vioavr/core/spi8x.hpp"
#include "vioavr/core/twi8x.hpp"
#include "vioavr/core/nvm_ctrl.hpp"
#include "vioavr/core/cpu_int.hpp"
#include "vioavr/core/wdt8x.hpp"
#include "vioavr/core/crc8x.hpp"
#include "vioavr/core/ccl.hpp"
#include "vioavr/core/tcd.hpp"
#include "vioavr/core/hires.hpp"
#include "vioavr/core/sigrow.hpp"
#include "vioavr/core/tce.hpp"
#include "vioavr/core/wex.hpp"
#include "vioavr/core/adcea.hpp"
#include "vioavr/core/xmegadc.hpp"
#include "vioavr/core/xmegaac.hpp"
#include "vioavr/core/zcd.hpp"
#include "vioavr/core/opamp.hpp"
#include "vioavr/core/cfd.hpp"
#include "vioavr/core/ptc.hpp"
#include "vioavr/core/lin.hpp"
#include "vioavr/core/xmega_dac.hpp"
#include "vioavr/core/ebi.hpp"
#include "vioavr/core/ircom.hpp"
#include "vioavr/core/dma.hpp"
#include "vioavr/core/rstctrl.hpp"
#include "vioavr/core/slpctrl.hpp"
#include "vioavr/core/syscfg.hpp"
#include "vioavr/core/vref.hpp"
#include "vioavr/core/bodctrl.hpp"
#include "vioavr/core/mvio.hpp"
#include "vioavr/core/clkctrl.hpp"
#include "vioavr/core/xmega_clkctrl.hpp"
#include "vioavr/core/eusart.hpp"
#include "vioavr/core/psc.hpp"
#include "vioavr/core/usi.hpp"
#include "vioavr/core/pll.hpp"
#include "vioavr/core/amplifier.hpp"
#include <map>
#include <sstream>
#include <iomanip>
#include <vector>

namespace vioavr::core {

static u8 compute_pin_mux_port_count_viospice(const DeviceDescriptor& device) noexcept
{
    u8 max_idx = 0;
    for (u8 i = 0; i < device.port_count; ++i) {
        const auto& p = device.ports[i];
        if (p.name.size() >= 5) {
            u8 idx = static_cast<u8>(p.name[4] - 'A');
            if (idx > max_idx) max_idx = idx;
        }
    }
    u8 needed = static_cast<u8>(max_idx + 1);
    return (needed > device.port_count) ? needed : device.port_count;
}

VioSpice::~VioSpice() {
    cpu_.set_trace_hook(nullptr);
    // Mirror Machine's teardown: destroy peripherals in reverse creation order
    // so that CCL (and any future peripheral that unregisters from the Event
    // System) is destroyed before the EventSystem it holds a raw pointer to.
    while (!owned_peripherals_.empty()) {
        owned_peripherals_.pop_back();
    }
    bus_.set_pin_map(nullptr);
    bus_.set_pin_mux(nullptr);
}

VioSpice::VioSpice(const DeviceDescriptor& device)
    : pin_mux_(compute_pin_mux_port_count_viospice(device)), bus_(device), cpu_(bus_)
{
    pin_map_ = std::make_unique<PinMap>();
    bus_.set_pin_map(pin_map_.get());
    bus_.set_pin_mux(&pin_mux_);
    cpu_.set_trace_hook(&trace_mux_);

    // 1. GPIO Ports
    for (u8 i = 0; i < device.port_count; ++i) {
        const auto& desc = device.ports[i];
        if (desc.name.empty()) continue;

        auto port = std::make_unique<GpioPort>(desc, pin_mux_);
        GpioPort* ptr = port.get();
        ports_.push_back(ptr);
        port_map_[std::string(desc.name)] = ptr;
        u8 port_idx = (desc.name.size() >= 5 && desc.name[0] == 'P')
                      ? static_cast<u8>(desc.name[4] - 'A') : i;
        port_idx_to_name_[port_idx] = std::string(desc.name);
        bus_.attach_peripheral(*port);
        owned_peripherals_.push_back(std::move(port));
    }

    // 1.5 PortMux (AVR8X) — also created when TCA/TCB/UART8x/SPI8x/TWI8x exist
    // (ATtiny chips have fixed routing, no TCAROUTEA register)
    if (device.portmux.tcaroutea_address != 0 || device.tca_count > 0 || device.tcb_count > 0 ||
        device.uart8x_count > 0 || device.spi8x_count > 0 || device.twi8x_count > 0) {
        auto pm = std::make_unique<PortMux>(device.portmux);
        port_mux_ = pm.get();
        port_mux_->set_pin_mux(&pin_mux_);
        for (u8 i = 0; i < static_cast<u8>(ports_.size()); ++i) {
            port_mux_->register_port(ports_[i]->port_address(), i);
        }
        bus_.attach_peripheral(*pm);
        owned_peripherals_.push_back(std::move(pm));
    }

    // 1.6 System Control Peripherals (AVR8X)
    if (device.rstctrl.rstfr_address != 0U) {
        auto p = std::make_unique<RstCtrl>(device.rstctrl);
        p->set_ccp_check_callback([this]() noexcept { return cpu_.cpu_control().is_ccp_unlocked(); });
        bus_.attach_peripheral(*p);
        owned_peripherals_.push_back(std::move(p));
    }
    if (device.slpctrl.ctrla_address != 0U) {
        auto p = std::make_unique<SlpCtrl>(device.slpctrl);
        cpu_.set_slp_ctrl(p.get());
        bus_.attach_peripheral(*p);
        owned_peripherals_.push_back(std::move(p));
    }
    if (device.syscfg.revid_address != 0U) {
        auto p = std::make_unique<SysCfg>(device.syscfg);
        bus_.attach_peripheral(*p);
        owned_peripherals_.push_back(std::move(p));
    }
    VRef* vref_ptr = nullptr;
    if (device.vref.ctrla_address != 0U) {
        auto p = std::make_unique<VRef>(device.vref);
        vref_ptr = p.get();
        bus_.attach_peripheral(*p);
        owned_peripherals_.push_back(std::move(p));
    }
    if (device.bod.ctrla_address != 0U) {
        auto p = std::make_unique<BodCtrl>(device.bod);
        p->set_ccp_check_callback([this]() noexcept { return cpu_.cpu_control().is_ccp_unlocked(); });
        bus_.attach_peripheral(*p);
        owned_peripherals_.push_back(std::move(p));
    }
    if (device.mvio.intctrl_address != 0U) {
        auto p = std::make_unique<Mvio>(device.mvio);
        p->set_memory_bus(&bus_);
        bus_.attach_peripheral(*p);
        owned_peripherals_.push_back(std::move(p));
    }
    // AVR8X ClkCtrl (MCLKCTRLA/MCLKCTRLB style)
    if (device.clkctrl.ctrla_address != 0U && device.tc_count == 0U) {
        auto p = std::make_unique<ClkCtrl>(device.clkctrl, device.cpu_frequency_hz);
        p->set_ccp_check_callback([this]() noexcept { return cpu_.cpu_control().is_ccp_unlocked(); });
        cpu_.set_clk_ctrl(p.get());
        bus_.attach_peripheral(*p);
        owned_peripherals_.push_back(std::move(p));
    }
    // XMEGA ClkCtrl (CLK.CTRL/PSCTRL/LOCK/RTCCTRL style at base 0x40)
    if (device.tc_count > 0U) {
        auto p = std::make_unique<XmegaClkCtrl>(0x40U, 0x41U, 0x42U, 0x43U, 0U, 0U, 0x50U, 0x51U);
        p->set_ccp_check_callback([this]() noexcept { return cpu_.cpu_control().is_ccp_unlocked(); });
        cpu_.set_xmega_clk_ctrl(p.get());
        bus_.attach_peripheral(*p);
        owned_peripherals_.push_back(std::move(p));
    }

    // 1.7 DMA + EventSystem (AVR8X)
    EventSystem* evsys = nullptr;
    if (device.evsys.strobe_address != 0) {
        auto e = std::make_unique<EventSystem>(device.evsys);
        evsys = e.get();
        evsys_ = e.get();
        e->set_memory_bus(&bus_);
        bus_.attach_peripheral(*e);
        owned_peripherals_.push_back(std::move(e));
    }

    if (device.dma_count > 0) {
        for (u8 i = 0; i < device.dma_count; ++i) {
            auto d = std::make_unique<Dma>(device.dmas[i]);
            d->set_memory_bus(&bus_);
            if (evsys) {
                d->set_event_system(evsys);
            }
            bus_.attach_peripheral(*d);
            owned_peripherals_.push_back(std::move(d));
        }
    }

    // Wire EVOUT routing: EVSYS user callbacks drive PortMux pins
    if (evsys && port_mux_ && device.evsys.evout_user_count > 0) {
        u8 evout_start = device.evsys.evout_user_start;
        for (u8 i = 0; i < device.evsys.evout_user_count; ++i) {
            evsys->register_user_callback(evout_start + i, [pm = port_mux_, i](bool level) {
                pm->drive_evout(i, level);
            });
        }
    }

    // 2. Classic Timers
    for (u8 i = 0; i < device.timer8_count; ++i) {
        const auto& desc = device.timers8[i];
        auto timer = std::make_unique<Timer8>("TIMER8_" + std::to_string(i), desc, &pin_mux_);
        timer->set_bus(bus_);
        if (desc.assr_address != 0U) timer2_ = timer.get();

        if (desc.ocra_pin_address != 0) {
            for (auto* port : ports_) {
                if (port->port_address() == desc.ocra_pin_address || port->pin_address() == desc.ocra_pin_address) {
                    timer->connect_compare_output_a(*port, desc.ocra_pin_bit);
                    break;
                }
            }
        }
        if (desc.ocrb_pin_address != 0) {
            for (auto* port : ports_) {
                if (port->port_address() == desc.ocrb_pin_address || port->pin_address() == desc.ocrb_pin_address) {
                    timer->connect_compare_output_b(*port, desc.ocrb_pin_bit);
                    break;
                }
            }
        }

        bus_.attach_peripheral(*timer);
        owned_peripherals_.push_back(std::move(timer));
    }

    for (u8 i = 0; i < device.timer16_count; ++i) {
        const auto& desc16 = device.timers16[i];
        auto timer = std::make_unique<Timer16>("TIMER16_" + std::to_string(i), desc16, &pin_mux_);
        timer->set_bus(bus_);

        if (desc16.ocra_pin_address != 0) {
            for (auto* port : ports_) {
                if (port->port_address() == desc16.ocra_pin_address || port->pin_address() == desc16.ocra_pin_address) {
                    timer->connect_compare_output_a(*port, desc16.ocra_pin_bit);
                    break;
                }
            }
        }
        if (desc16.ocrb_pin_address != 0) {
            for (auto* port : ports_) {
                if (port->port_address() == desc16.ocrb_pin_address || port->pin_address() == desc16.ocrb_pin_address) {
                    timer->connect_compare_output_b(*port, desc16.ocrb_pin_bit);
                    break;
                }
            }
        }
        if (desc16.ocrc_pin_address != 0) {
            for (auto* port : ports_) {
                if (port->port_address() == desc16.ocrc_pin_address || port->pin_address() == desc16.ocrc_pin_address) {
                    timer->connect_compare_output_c(*port, desc16.ocrc_pin_bit);
                    break;
                }
            }
        }
        if (desc16.ocrd_pin_address != 0) {
            for (auto* port : ports_) {
                if (port->port_address() == desc16.ocrd_pin_address || port->pin_address() == desc16.ocrd_pin_address) {
                    timer->connect_compare_output_d(*port, desc16.ocrd_pin_bit);
                    break;
                }
            }
        }
        if (desc16.icp_pin_address != 0) {
            for (auto* port : ports_) {
                if (port->port_address() == desc16.icp_pin_address || port->pin_address() == desc16.icp_pin_address) {
                    timer->connect_input_capture(*port, desc16.icp_pin_bit);
                    break;
                }
            }
        }
        if (desc16.t_pin_address != 0) {
            for (auto* port : ports_) {
                if (port->port_address() == desc16.t_pin_address || port->pin_address() == desc16.t_pin_address) {
                    timer->connect_external_clock(*port, desc16.t_pin_bit);
                    break;
                }
            }
        }

        bus_.attach_peripheral(*timer);
        owned_peripherals_.push_back(std::move(timer));
    }

    // 2.5 AVR8X Timers (TCA, TCB, RTC)
    std::vector<Tca*> tca_instances;
    for (u8 i = 0; i < device.tca_count; ++i) {
        auto timer = std::make_unique<Tca>("TCA" + std::to_string(i), device.timers_tca[i]);
        timer->set_memory_bus(&bus_);
        timer->set_event_system(evsys);
        if (port_mux_) {
            timer->set_port_mux(port_mux_);
            port_mux_->add_observer(timer.get());
        }
        tca_instances.push_back(timer.get());
        bus_.attach_peripheral(*timer);
        owned_peripherals_.push_back(std::move(timer));
    }

    for (u8 i = 0; i < device.tcb_count; ++i) {
        auto timer = std::make_unique<Tcb>("TCB" + std::to_string(i), device.timers_tcb[i]);
        timer->set_memory_bus(&bus_);
        timer->set_event_system(evsys);
        if (port_mux_) {
            timer->set_port_mux(port_mux_);
            port_mux_->add_observer(timer.get());
        }
        for (auto* tca : tca_instances) {
            tca->add_event_clock_consumer([t = timer.get()] { t->on_cascade_clock(); });
        }
        bus_.attach_peripheral(*timer);
        owned_peripherals_.push_back(std::move(timer));
    }

    for (u8 i = 0; i < device.rtc_count; ++i) {
        auto timer = std::make_unique<Rtc>(device.timers_rtc[i]);
        timer->set_memory_bus(&bus_);
        timer->set_event_system(evsys);
        bus_.attach_peripheral(*timer);
        owned_peripherals_.push_back(std::move(timer));
    }

    // Timer10 (HV devices / ATmega32U4 Timer4)
    for (u8 i = 0; i < device.timer10_count; ++i) {
        const auto& desc = device.timers10[i];
        auto timer = std::make_unique<Timer10>("TIMER10_" + std::to_string(i), desc);
        timer->set_bus(bus_);
        auto find_port = [&](u16 port_addr) -> GpioPort* {
            if (port_addr == 0U) return nullptr;
            for (auto* port : ports_) {
                if (port && port->port_address() == port_addr) return port;
            }
            return nullptr;
        };
        if (auto* p = find_port(desc.ocra_pin_address))     timer->connect_compare_output_a(*p, desc.ocra_pin_bit);
        if (auto* p = find_port(desc.ocra_neg_pin_address)) timer->connect_compare_output_a_inverted(*p, desc.ocra_neg_pin_bit);
        if (auto* p = find_port(desc.ocrb_pin_address))     timer->connect_compare_output_b(*p, desc.ocrb_pin_bit);
        if (auto* p = find_port(desc.ocrb_neg_pin_address)) timer->connect_compare_output_b_inverted(*p, desc.ocrb_neg_pin_bit);
        if (auto* p = find_port(desc.ocrd_pin_address))     timer->connect_compare_output_d(*p, desc.ocrd_pin_bit);
        if (auto* p = find_port(desc.ocrd_neg_pin_address)) timer->connect_compare_output_d_inverted(*p, desc.ocrd_neg_pin_bit);
        bus_.attach_peripheral(*timer);
        owned_peripherals_.push_back(std::move(timer));
    }

    // 3. Analog
    for (u8 i = 0; i < device.adc_count; ++i) {
        auto adc = std::make_unique<Adc>("ADC" + std::to_string(i), device.adcs[i], pin_mux_, i, 0);
        adc->set_bus(bus_);
        adc->bind_signal_bank(analog_signal_bank_);
        if (pin_map_) {
            adc->bind_pin_map(*pin_map_);
        }
        adc->set_vref(device.operating_voltage_v);
        bus_.attach_peripheral(*adc);
        owned_peripherals_.push_back(std::move(adc));
    }

    for (u8 i = 0; i < device.adc8x_count; ++i) {
        auto adc = std::make_unique<Adc8x>(device.adcs8x[i]);
        adc->set_memory_bus(&bus_);
        adc->set_event_system(evsys);
        adc->set_analog_signal_bank(&analog_signal_bank_);
        adc->set_vdd(device.operating_voltage_v);
        adc->set_vref_peripheral(vref_ptr);
        bus_.attach_peripheral(*adc);
        owned_peripherals_.push_back(std::move(adc));
    }

    for (u8 i = 0; i < device.adc10b_count; ++i) {
        auto adc = std::make_unique<Adc10b>(device.adcs10b[i]);
        adc->set_memory_bus(&bus_);
        adc->set_analog_signal_bank(&analog_signal_bank_);
        bus_.attach_peripheral(*adc);
        owned_peripherals_.push_back(std::move(adc));
    }

    for (u8 i = 0; i < device.ac8x_count; ++i) {
        auto ac = std::make_unique<Ac8x>("AC" + std::to_string(i), device.acs8x[i]);
        ac->set_memory_bus(&bus_);
        ac->set_event_system(evsys);
        ac->set_analog_signal_bank(&analog_signal_bank_);
        ac->set_vdd(device.operating_voltage_v);
        ac->set_vref_peripheral(vref_ptr);
        bus_.attach_peripheral(*ac);
        owned_peripherals_.push_back(std::move(ac));
    }

    for (u8 i = 0; i < device.dac_count; ++i) {
        auto dac = std::make_unique<Dac>("DAC" + std::to_string(i), device.dacs[i]);
        dac->set_memory_bus(&bus_);
        dac->set_analog_signal_bank(&analog_signal_bank_);
        dac->set_vref(device.operating_voltage_v);
        dacs_.push_back(dac.get());
        bus_.attach_peripheral(*dac);
        owned_peripherals_.push_back(std::move(dac));
    }

    for (u8 i = 0; i < device.dac8x_count; ++i) {
        auto dac = std::make_unique<Dac8x>(device.dacs8x[i], i);
        dac->set_analog_signal_bank(&analog_signal_bank_);
        dac->set_vref(device.operating_voltage_v);
        dac->set_vref_peripheral(vref_ptr);
        dac->set_pin_mux(&pin_mux_);
        dac8xs_.push_back(dac.get());
        bus_.attach_peripheral(*dac);
        owned_peripherals_.push_back(std::move(dac));
    }

    // 4. Communication
    for (u8 i = 0; i < device.uart_count; ++i) {
        auto u = std::make_unique<Uart>("UART" + std::to_string(i), device.uarts[i], pin_mux_);
        if (i == 0) uart0_ = u.get();
        bus_.attach_peripheral(*u);
        owned_peripherals_.push_back(std::move(u));
    }

    for (u8 i = 0; i < device.uart8x_count; ++i) {
        auto uart = std::make_unique<Uart8x>(device.uarts8x[i], pin_mux_);
        uart->set_memory_bus(&bus_);
        uart->set_event_system(evsys);
        uart->set_port_mux(port_mux_);
        if (port_mux_) port_mux_->add_observer(uart.get());
        if (i == 0) uart8x0_ = uart.get();
        bus_.attach_peripheral(*uart);
        owned_peripherals_.push_back(std::move(uart));
    }

    for (u8 i = 0; i < device.spi_count; ++i) {
        auto spi = std::make_unique<Spi>("SPI" + std::to_string(i), device.spis[i], &pin_mux_);
        bus_.attach_peripheral(*spi);
        owned_peripherals_.push_back(std::move(spi));
    }

    for (u8 i = 0; i < device.spi8x_count; ++i) {
        auto spi = std::make_unique<Spi8x>(device.spis8x[i]);
        spi->set_memory_bus(&bus_);
        spi->set_event_system(evsys);
        spi->set_port_mux(port_mux_);
        bus_.attach_peripheral(*spi);
        owned_peripherals_.push_back(std::move(spi));
    }

    for (u8 i = 0; i < device.twi_count; ++i) {
        auto twi = std::make_unique<Twi>("TWI" + std::to_string(i), device.twis[i], &pin_mux_);
        bus_.attach_peripheral(*twi);
        owned_peripherals_.push_back(std::move(twi));
    }

    for (u8 i = 0; i < device.twi8x_count; ++i) {
        auto twi = std::make_unique<Twi8x>(device.twis8x[i]);
        twi->set_memory_bus(&bus_);
        twi->set_event_system(evsys);
        twi->set_port_mux(port_mux_);
        bus_.attach_peripheral(*twi);
        owned_peripherals_.push_back(std::move(twi));
    }

    for (u8 i = 0; i < device.usi_count; ++i) {
        auto usi = std::make_unique<Usi>("USI", device.usis[i]);
        bus_.attach_peripheral(*usi);
        owned_peripherals_.push_back(std::move(usi));
    }

    // Wire Timer0 -> USI for USICS=10 clock source
    if (device.usi_count > 0 && device.timer8_count > 0) {
        Usi* usi_ptr = nullptr;
        Timer8* t8_ptr = nullptr;
        for (auto& p : owned_peripherals_) {
            if (auto* u = dynamic_cast<Usi*>(p.get())) {
                usi_ptr = u;
            }
            if (auto* t = dynamic_cast<Timer8*>(p.get())) {
                if (t->name() == "TIMER8_0") t8_ptr = t;
            }
        }
        if (usi_ptr && t8_ptr) {
            t8_ptr->connect_usi_timer0_clock(*usi_ptr);
        }
    }

    for (u8 i = 0; i < device.eusart_count; ++i) {
        auto eusart = std::make_unique<Eusart>("EUSART", device.eusarts[i]);
        if (uart0_ && i == 0U) {
            eusart->set_shared_usart(uart0_);
            uart0_->set_mode_partner(eusart.get());
        }
        bus_.attach_peripheral(*eusart);
        owned_peripherals_.push_back(std::move(eusart));
    }

    for (u8 i = 0; i < device.psc_count; ++i) {
        auto psc = std::make_unique<Psc>("PSC", device.pscs[i], &pin_mux_);
        bus_.attach_peripheral(*psc);
        owned_peripherals_.push_back(std::move(psc));
    }

    // 5. EEPROM
    for (u8 i = 0; i < device.eeprom_count; ++i) {
        auto eeprom = std::make_unique<Eeprom>("EEPROM" + std::to_string(i), device.eeproms[i]);
        eeprom->set_memory_bus(&bus_);
        if (i == 0) bus_.set_eeprom(eeprom.get());
        bus_.attach_peripheral(*eeprom);
        owned_peripherals_.push_back(std::move(eeprom));
    }

    // 6. Watchdog
    for (u8 i = 0; i < device.wdt_count; ++i) {
        auto wdt = std::make_unique<WatchdogTimer>("WDT", device.wdts[i], cpu_);
        cpu_.set_watchdog_timer(wdt.get());
        bus_.attach_peripheral(*wdt);
        owned_peripherals_.push_back(std::move(wdt));
    }

    for (u8 i = 0; i < device.wdt8x_count; ++i) {
        auto wdt = std::make_unique<Wdt8x>(device.wdts8x[i], cpu_);
        if (i == 0) cpu_.set_wdt8x(wdt.get());
        bus_.attach_peripheral(*wdt);
        owned_peripherals_.push_back(std::move(wdt));
    }

    // 7. NVM Controller (family comes from the generated descriptor)
    for (u8 i = 0; i < device.nvm_ctrl_count; ++i) {
        const auto& desc = device.nvm_ctrls[i];
        auto nvm = std::make_unique<NvmCtrl>(desc);
        nvm->set_ccp_check_callback([this]() noexcept { return cpu_.cpu_control().is_ccp_spm_unlocked(); });
        nvm->set_ccp_ioreg_check_callback([this]() noexcept { return cpu_.cpu_control().is_ccp_unlocked(); });
        nvm->set_bus(bus_);
        if (i == 0) bus_.set_nvm_ctrl(nvm.get());
        bus_.attach_peripheral(*nvm);
        owned_peripherals_.push_back(std::move(nvm));
    }

    // 8. CPUINT (Modern Interrupt Controller)
    for (u8 i = 0; i < device.cpu_int_count; ++i) {
        auto cpu_int = std::make_unique<CpuInt>(device.cpu_ints[i]);
        cpu_int->set_ccp_check_callback([this]() noexcept { return cpu_.cpu_control().is_ccp_unlocked(); });
        if (i == 0) bus_.set_cpu_int(cpu_int.get());
        bus_.attach_peripheral(*cpu_int);
        owned_peripherals_.push_back(std::move(cpu_int));
    }

    // 9. External Interrupts
    for (u8 i = 0; i < device.ext_interrupt_count; ++i) {
        const std::string exint_name = (i == 0U) ? "EXINT" : ("EXINT" + std::to_string(i));
        auto ext_int = std::make_unique<ExtInterrupt>(exint_name, device.ext_interrupts[i], pin_mux_, i);
        bus_.attach_peripheral(*ext_int);
        owned_peripherals_.push_back(std::move(ext_int));
    }

    // 10. Pin Change Interrupts
    for (u8 i = 0; i < device.pcint_count; ++i) {
        GpioPort* target_port = nullptr;
        if (device.pcints[i].port_pin_address != 0U) {
            for (auto* port : ports_) {
                if (port && port->pin_address() == device.pcints[i].port_pin_address) {
                    target_port = port;
                    break;
                }
            }
        }
        if (!target_port && i < ports_.size()) target_port = ports_[i];
        if (target_port) {
            auto pcint = std::make_unique<PinChangeInterrupt>("PCINT" + std::to_string(i),
                device.pcints[i], *target_port, pcint_shared_state_, i == 0);
            bus_.attach_peripheral(*pcint);
            owned_peripherals_.push_back(std::move(pcint));
        }
    }

    // 11. Analog Comparator
    for (int i = 0; i < static_cast<int>(device.ac_count); ++i) {
        const auto& desc = device.acs[i];
        auto ac = std::make_unique<AnalogComparator>("AC" + std::to_string(i), desc, pin_mux_, static_cast<u8>(i));
        
        u8 pos_chan = 0;
        u8 neg_chan = 0;
        if (pin_map_) {
            if (auto ext_id = pin_map_->get_external_id_by_addr(desc.aip_pin_address, desc.aip_pin_bit)) {
                pos_chan = *ext_id;
            }
            if (auto ext_id = pin_map_->get_external_id_by_addr(desc.aim_pin_address, desc.aim_pin_bit)) {
                neg_chan = *ext_id;
            }
        }
        ac->bind_signal_bank(analog_signal_bank_, pos_chan, neg_chan);

        for (auto& p : owned_peripherals_) {
            if (auto* t16 = dynamic_cast<Timer16*>(p.get())) {
                if (t16->descriptor().timer_index == 1) t16->connect_analog_comparator(*ac);
            }
        }
        bus_.attach_peripheral(*ac);
        owned_peripherals_.push_back(std::move(ac));
    }

    // Wire ADC auto-trigger sources (AC, Timer8, Timer16, PSC)
    {
        Adc* adc = nullptr;
        for (auto& p : owned_peripherals_) {
            if (auto* a = dynamic_cast<Adc*>(p.get())) {
                adc = a;
                break;
            }
        }
        if (adc) {
            for (auto& p : owned_peripherals_) {
                if (auto* ac = dynamic_cast<AnalogComparator*>(p.get())) {
                    adc->connect_comparator_auto_trigger(*ac);
                    u8 psc_idx = ac->name().back() - '0';
                    for (auto& p2 : owned_peripherals_) {
                        if (auto* psc = dynamic_cast<Psc*>(p2.get())) {
                            std::string psc_target = "PSC" + std::to_string(psc_idx);
                            if (psc->name() == psc_target || psc->name() == "PSC") {
                                ac->connect_psc_fault(*psc);
                            }
                        }
                    }
                }
                if (auto* t8 = dynamic_cast<Timer8*>(p.get())) {
                    adc->connect_timer_compare_auto_trigger(*t8);
                    adc->connect_timer_overflow_auto_trigger(*t8);
                }
                if (auto* t16 = dynamic_cast<Timer16*>(p.get())) {
                    t16->connect_adc(*adc);
                }
                if (auto* ext = dynamic_cast<ExtInterrupt*>(p.get())) {
                    adc->connect_external_interrupt_0_auto_trigger(*ext);
                }
                if (auto* psc = dynamic_cast<Psc*>(p.get())) {
                    psc->connect_adc_trigger(*adc);
                }
            }
        }
    }

    // 12. CCL
    if (device.ccl.ctrla_address != 0) {
        auto c = std::make_unique<Ccl>(device.ccl);
        c->set_memory_bus(&bus_);
        c->set_event_system(evsys);
        c->set_pin_mux(&pin_mux_);
        bus_.attach_peripheral(*c);
        owned_peripherals_.push_back(std::move(c));
    }

    // 13. CRC (AVR8X)
    for (u8 i = 0; i < device.crc8x_count; ++i) {
        auto crc = std::make_unique<Crc8x>(device.crcs8x[i], bus_.flash_words());
        bus_.attach_peripheral(*crc);
        owned_peripherals_.push_back(std::move(crc));
    }

    // 14. TCD
    for (u8 i = 0; i < device.tcd_count; ++i) {
        auto tcd = std::make_unique<Tcd>(device.timers_tcd[i]);
        tcd->set_ccp_check_callback([this]() noexcept { return cpu_.cpu_control().is_ccp_unlocked(); });
        tcd->set_pin_mux(&pin_mux_);
        bus_.attach_peripheral(*tcd);
        owned_peripherals_.push_back(std::move(tcd));
    }

    // 14b. TCE (LA/EB family) — collect raw pointers for WEX pairing
    std::vector<Tce*> tce_ptrs;
    tce_ptrs.reserve(device.tce_count);
    for (u8 i = 0; i < device.tce_count; ++i) {
        auto tce = std::make_unique<Tce>("TCE" + std::to_string(i), device.timers_tce[i]);
        tce->set_memory_bus(&bus_);
        tce->set_event_system(evsys);
        if (port_mux_) {
            tce->set_port_mux(port_mux_);
            port_mux_->add_observer(tce.get());
        }
        tce_ptrs.push_back(tce.get());
        bus_.attach_peripheral(*tce);
        owned_peripherals_.push_back(std::move(tce));
    }

    // 14b2. WEX (AVR-Ex Waveform Extension) — pair with companion TCE
    for (u8 i = 0; i < device.wex_count; ++i) {
        auto wex = std::make_unique<Wex>("WEX" + std::to_string(i), device.wexs[i]);
        if (i < tce_ptrs.size()) {
            tce_ptrs[i]->set_wex(wex.get());
        }
        bus_.attach_peripheral(*wex);
        owned_peripherals_.push_back(std::move(wex));
    }

    // 14c. TC (XMEGA 16-bit Timer/Counter) — collect raw pointers for AWEX/HIRES pairing
    std::vector<Tc*> tc_ptrs;
    tc_ptrs.reserve(device.tc_count);
    for (u8 i = 0; i < device.tc_count; ++i) {
        auto tc = std::make_unique<Tc>("TC" + std::to_string(i), device.timers_tc[i]);
        tc->set_memory_bus(&bus_);
        tc->set_event_system(evsys);
        if (port_mux_) {
            tc->set_port_mux(port_mux_);
            port_mux_->add_observer(tc.get());
        }
        tc->set_pin_mux(&pin_mux_);
        {
            char port_letter = static_cast<char>(device.timers_tc[i].port_letter);
            if (!port_letter) {
                u16 tc_base = device.timers_tc[i].ctrla_address;
                if (tc_base >= 0x0800 && tc_base < 0x0900) port_letter = 'C';
                else if (tc_base >= 0x0900 && tc_base < 0x0A00) port_letter = 'D';
                else if (tc_base >= 0x0A00 && tc_base < 0x0B00) port_letter = 'E';
                else if (tc_base >= 0x0B00 && tc_base < 0x0C00) port_letter = 'F';
            }
            if (port_letter) {
                // ATxmega TC0/TC1/TC4/TC5 (0x0800..0x0BFF) store WGMODE in CTRLB, not CTRLD.
                tc->set_wg_mode_in_ctrld(false);
                for (u8 p = 0; p < device.port_count; ++p) {
                    auto& pn = device.ports[p].name;
                    if (pn.size() > 4 && pn[4] == port_letter) {
                        tc->set_port_index(static_cast<u8>(pn[4] - 'A'));
                        break;
                    }
                }
            }
        }
        tc_ptrs.push_back(tc.get());
        bus_.attach_peripheral(*tc);
        owned_peripherals_.push_back(std::move(tc));
    }

    // 14d. AWEX (XMEGA Advanced Waveform Extension) — pair with companion TC
    for (u8 i = 0; i < device.awex_count; ++i) {
        auto awex = std::make_unique<Awex>("AWEX" + std::to_string(i), device.awexs[i]);
        awex->set_memory_bus(&bus_);
        if (port_mux_) {
            awex->set_port_mux(port_mux_);
        }
        awex->set_pin_mux(&pin_mux_);
        if (i < tc_ptrs.size()) {
            tc_ptrs[i]->set_awex(awex.get());
        }
        bus_.attach_peripheral(*awex);
        owned_peripherals_.push_back(std::move(awex));
    }

    // 14d2. HIRES (XMEGA High-Resolution Extension) — pair with TC0/TC1 on the same port
    for (u8 i = 0; i < device.hires_count; ++i) {
        const u16 base = device.hires[i].ctrla_address;
        if (base == 0U) continue;
        char port_letter = 0;
        if (base >= 0x0800U && base < 0x0900U) port_letter = 'C';
        else if (base >= 0x0900U && base < 0x0A00U) port_letter = 'D';
        else if (base >= 0x0A00U && base < 0x0B00U) port_letter = 'E';
        else if (base >= 0x0B00U && base < 0x0C00U) port_letter = 'F';
        const std::string hires_name = port_letter ? (std::string("HIRES") + port_letter) : ("HIRES" + std::to_string(i));
        auto hires = std::make_unique<Hires>(hires_name, device.hires[i]);
        for (std::size_t t = 0; t < tc_ptrs.size(); ++t) {
            const u16 tc_base = device.timers_tc[t].ctrla_address;
            char tc_port = static_cast<char>(device.timers_tc[t].port_letter);
            if (!tc_port) {
                if (tc_base >= 0x0800U && tc_base < 0x0900U) tc_port = 'C';
                else if (tc_base >= 0x0900U && tc_base < 0x0A00U) tc_port = 'D';
                else if (tc_base >= 0x0A00U && tc_base < 0x0B00U) tc_port = 'E';
                else if (tc_base >= 0x0B00U && tc_base < 0x0C00U) tc_port = 'F';
            }
            if (port_letter != 0 && tc_port == port_letter) {
                const u8 tc_idx = ((tc_base & 0x00F0U) >= 0x0040U) ? 1U : 0U;
                tc_ptrs[t]->set_hires(hires.get(), tc_idx);
            }
        }
        bus_.attach_peripheral(*hires);
        owned_peripherals_.push_back(std::move(hires));
    }

    // 14d3. SIGROW / USERROW (AVR8X/Dx/Ex)
    if (device.sigrow.base_address != 0U && device.sigrow.size > 0U) {
        auto sr = std::make_unique<SigRow>(device.sigrow);
        bus_.attach_peripheral(*sr);
        owned_peripherals_.push_back(std::move(sr));
    }
    if (device.userrow.base_address != 0U && device.userrow.size > 0U) {
        auto ur = std::make_unique<UserRow>(device.userrow);
        bus_.attach_peripheral(*ur);
        owned_peripherals_.push_back(std::move(ur));
    }

    // 14e. AdcEa (EA 12-bit diff ADC)
    for (u8 i = 0; i < device.adcea_count; ++i) {
        auto adc = std::make_unique<AdcEa>(device.adceas[i]);
        adc->set_memory_bus(&bus_);
        adc->set_analog_signal_bank(&analog_signal_bank_);
        bus_.attach_peripheral(*adc);
        owned_peripherals_.push_back(std::move(adc));
    }

    // 14f. XMEGA ADC
    for (u8 i = 0; i < device.adc_xmega_count; ++i) {
        auto adc = std::make_unique<XmegaAdc>(device.adcs_xmega[i]);
        adc->set_memory_bus(&bus_);
        adc->set_analog_signal_bank(&analog_signal_bank_);
        bus_.attach_peripheral(*adc);
        owned_peripherals_.push_back(std::move(adc));
    }

    // 14g. XMEGA AC
    for (u8 i = 0; i < device.ac_xmega_count; ++i) {
        auto ac = std::make_unique<XmegaAc>(device.acs_xmega[i]);
        ac->set_memory_bus(&bus_);
        ac->set_analog_signal_bank(&analog_signal_bank_);
        bus_.attach_peripheral(*ac);
        owned_peripherals_.push_back(std::move(ac));
    }

    // 15. USB
    for (u8 i = 0; i < device.usb_count; ++i) {
        auto usb = std::make_unique<Usb>("USB", device.usbs[i]);
        bus_.attach_peripheral(*usb);
        owned_peripherals_.push_back(std::move(usb));
    }

    // USB8x (DU / XMEGA)
    for (u8 i = 0; i < device.usb8x_count; ++i) {
        auto usb = std::make_unique<Usb8x>(device.usbs8x[i]);
        usb->set_memory_bus(&bus_);
        bus_.attach_peripheral(*usb);
        owned_peripherals_.push_back(std::move(usb));
    }

    // XMEGA DAC
    for (u8 i = 0; i < device.xmega_dac_count; ++i) {
        auto dac = std::make_unique<XmegaDac>("XDAC" + std::to_string(i), device.xmega_dacs[i], i);
        dac->set_memory_bus(&bus_);
        dac->set_analog_signal_bank(&analog_signal_bank_);
        dac->set_vref(bus_.device().operating_voltage_v);
        bus_.attach_peripheral(*dac);
        xmega_dacs_.push_back(dac.get());
        owned_peripherals_.push_back(std::move(dac));
    }

    // EBI (External Bus Interface)
    for (u8 i = 0; i < device.ebi_count; ++i) {
        auto ebi = std::make_unique<Ebi>("EBI", device.ebis[i]);
        ebi->set_memory_bus(&bus_);
        bus_.attach_peripheral(*ebi);
        bus_.set_ebi(ebi.get());
        owned_peripherals_.push_back(std::move(ebi));
    }

    // IRCOM (IR Communication Module)
    for (u8 i = 0; i < device.ircom_count; ++i) {
        auto ircom = std::make_unique<Ircom>("IRCOM", device.ircoms[i]);
        ircom->set_memory_bus(&bus_);
        ircom->set_pin_mux(&pin_mux_);
        if (device.ircoms[i].pin_address != 0) {
            for (auto* port : ports_) {
                if (port && port->port_address() == device.ircoms[i].pin_address) {
                    if (port->name().size() >= 5) {
                        u8 port_letter = static_cast<u8>(port->name()[4] - 'A');
                        ircom->set_output_pin(port_letter, device.ircoms[i].pin_bit_index);
                    }
                    break;
                }
            }
        } else {
            // Default to first available GPIO port, bit 0
            for (auto* port : ports_) {
                if (port && port->name().size() >= 5) {
                    ircom->set_output_pin(static_cast<u8>(port->name()[4] - 'A'), 0);
                    break;
                }
            }
        }
        bus_.attach_peripheral(*ircom);
        owned_peripherals_.push_back(std::move(ircom));
    }

    // 16. LCD
    for (u8 i = 0; i < device.lcd_count; ++i) {
        auto lcd = std::make_unique<LcdController>("LCD", device.lcds[i], pin_mux_);
        lcd_ = lcd.get();
        bus_.attach_peripheral(*lcd);
        owned_peripherals_.push_back(std::move(lcd));
    }

    // 17. CAN
    for (u8 i = 0; i < device.can_count; ++i) {
        auto can = std::make_unique<CanBus>("CAN" + std::to_string(i), device.cans[i]);
        bus_.attach_peripheral(*can);
        owned_peripherals_.push_back(std::move(can));
    }

    // 18. Amplifiers
    for (u8 i = 0; i < device.amplifier_count; ++i) {
        auto amp = std::make_unique<At90Amplifier>("AMP" + std::to_string(i), device.amplifiers[i], pin_mux_);
        bus_.attach_peripheral(*amp);
        owned_peripherals_.push_back(std::move(amp));
    }

    // 19. ZCD
    for (u8 i = 0; i < device.zcd_count; ++i) {
        auto zcd = std::make_unique<Zcd>(device.zcds[i], i);
        zcd->set_analog_signal_bank(&analog_signal_bank_);
        zcd->set_input_channel(static_cast<u8>(100 + i));
        zcd->set_vdd(device.operating_voltage_v);
        if (i == 0) bus_.set_zcd(zcd.get());
        bus_.attach_peripheral(*zcd);
        owned_peripherals_.push_back(std::move(zcd));
    }

    // 20. OPAMP
    for (u8 i = 0; i < device.opamp_count; ++i) {
        auto op = std::make_unique<Opamp>(device.opamps[i], i);
        op->set_analog_signal_bank(&analog_signal_bank_);
        op->set_vdd(device.operating_voltage_v);
        bus_.attach_peripheral(*op);
        owned_peripherals_.push_back(std::move(op));
    }

    // 21. CFD
    for (u8 i = 0; i < device.cfd_count; ++i) {
        auto cfd = std::make_unique<Cfd>(device.cfds[i]);
        cfd->set_memory_bus(&bus_);
        bus_.attach_peripheral(*cfd);
        owned_peripherals_.push_back(std::move(cfd));
    }

    // 22. PTC
    for (u8 i = 0; i < device.ptc_count; ++i) {
        auto ptc = std::make_unique<Ptc>(device.ptcs[i]);
        bus_.attach_peripheral(*ptc);
        owned_peripherals_.push_back(std::move(ptc));
    }

    // 23. LIN
    for (u8 i = 0; i < device.lin_count; ++i) {
        auto lin = std::make_unique<LinUART>(device.lins[i]);
        lin->set_memory_bus(&bus_);
        lin->set_pin_mux(&pin_mux_);
        bus_.attach_peripheral(*lin);
        owned_peripherals_.push_back(std::move(lin));
    }

    // 24. PLL Controller
    u16 pll_addr = 0;
    if (device.psc_count > 0) pll_addr = device.pscs[0].pllcsr_address;
    else if (device.usb_count > 0) pll_addr = device.usbs[0].pllcsr_address;
    else if (device.pllcsr_address != 0U) pll_addr = device.pllcsr_address;
    if (pll_addr != 0) {
        auto pll = std::make_unique<PllController>(pll_addr);
        bus_.attach_peripheral(*pll);
        owned_peripherals_.push_back(std::move(pll));
    }

    // 25. XMEM
    if (device.xmem.xmcra_address != 0) {
        auto xmem = std::make_unique<Xmem>(bus_.device(), cpu_.cpu_control());
        bus_.attach_peripheral(*xmem);
        bus_.set_xmem(xmem.get());
        owned_peripherals_.push_back(std::move(xmem));
    }

    // PinMux callback (set after all peripherals created to capture runtime pin changes)
    pin_mux_.set_callback([this](u8 port_idx, u8 bit_idx, const PinState& state) {
        PinStateChange change;
        auto it = port_idx_to_name_.find(port_idx);
        if (it != port_idx_to_name_.end()) {
            change.port_name = it->second;
        } else {
            change.port_name = "PORT?";
        }
        change.bit_index = bit_idx;
        change.level = state.drive_level;
        change.is_output = state.is_output;
        change.wired_and = state.is_wired_and;
        change.cycle_stamp = cpu_.cycles();
        pending_pin_changes_.push_back(std::move(change));
    });

    // Wire AVR8X peripherals to CPU (constructor ran before these were created)
    for (auto& p : owned_peripherals_) {
        if (auto* wdt = dynamic_cast<Wdt8x*>(p.get())) {
            cpu_.set_wdt8x(wdt);
        } else if (auto* rst = dynamic_cast<RstCtrl*>(p.get())) {
            cpu_.set_rst_ctrl(rst);
        } else if (auto* slp = dynamic_cast<SlpCtrl*>(p.get())) {
            cpu_.set_slp_ctrl(slp);
        } else if (auto* clk = dynamic_cast<ClkCtrl*>(p.get())) {
            cpu_.set_clk_ctrl(clk);
        } else if (auto* xclk = dynamic_cast<XmegaClkCtrl*>(p.get())) {
            cpu_.set_xmega_clk_ctrl(xclk);
        }
    }

    set_quantum(1000);
}

bool VioSpice::load_hex(std::string_view path) {
    try {
        HexImage image = HexImageLoader::load_file(path, bus_.device());
        if (image.flash_words.empty()) {
            set_error("HEX image contains no flash data", 2);
            return false;
        }
        bus_.load_image(image);
        return true;
    } catch (const std::exception& e) {
        set_error(e.what(), 2);
        return false;
    } catch (...) {
        set_error("Unknown error loading HEX image", 2);
        return false;
    }
}

bool VioSpice::load_hex_image(const HexImage& image) {
    bus_.load_image(image);
    return true;
}

void VioSpice::set_pin_map(std::unique_ptr<PinMap> pin_map) {
    pin_map_ = std::move(pin_map);
    bus_.set_pin_map(pin_map_.get());
    if (pin_map_) {
        for (auto& p : owned_peripherals_) {
            if (auto* adc = dynamic_cast<Adc*>(p.get())) {
                adc->bind_pin_map(*pin_map_);
            } else if (auto* ac = dynamic_cast<AnalogComparator*>(p.get())) {
                const auto& desc = ac->descriptor();
                u8 pos_chan = 0;
                u8 neg_chan = 0;
                if (auto ext_id = pin_map_->get_external_id_by_addr(desc.aip_pin_address, desc.aip_pin_bit)) {
                    pos_chan = static_cast<u8>(*ext_id);
                }
                if (auto ext_id = pin_map_->get_external_id_by_addr(desc.aim_pin_address, desc.aim_pin_bit)) {
                    neg_chan = static_cast<u8>(*ext_id);
                }
                ac->bind_signal_bank(analog_signal_bank_, pos_chan, neg_chan);
            }
        }
    }
}

void VioSpice::add_pin_mapping(std::string_view port_name, u8 bit_index, u32 external_id, std::string_view label) {
    if (pin_map_) {
        u16 addr = 0;
        auto it = port_map_.find(std::string(port_name));
        if (it != port_map_.end()) addr = it->second->pin_address();
        pin_map_->add_mapping(port_name, addr, bit_index, external_id, label);

        // Re-bind analog comparators since the pin map has been updated
        for (auto& p : owned_peripherals_) {
            if (auto* ac = dynamic_cast<AnalogComparator*>(p.get())) {
                const auto& desc = ac->descriptor();
                u8 pos_chan = 0;
                u8 neg_chan = 0;
                if (auto ext_id = pin_map_->get_external_id_by_addr(desc.aip_pin_address, desc.aip_pin_bit)) {
                    pos_chan = static_cast<u8>(*ext_id);
                }
                if (auto ext_id = pin_map_->get_external_id_by_addr(desc.aim_pin_address, desc.aim_pin_bit)) {
                    neg_chan = static_cast<u8>(*ext_id);
                }
                ac->bind_signal_bank(analog_signal_bank_, pos_chan, neg_chan);
            }
        }
    }
}

void VioSpice::add_trace_hook(ITraceHook* hook) {
    trace_mux_.add_hook(hook);
}

void VioSpice::set_external_pin(u32 external_id, PinLevel level) {
    if (!pin_map_) return;
    auto mapping = pin_map_->get_mapping_by_external(external_id);
    if (mapping) {
        auto it = port_map_.find(mapping->port_name);
        if (it != port_map_.end()) {
            bus_.propagate_external_pin_change(it->second->pin_address(), mapping->bit_index, level);
        }
    }
}

void VioSpice::set_external_voltage(u8 channel, double voltage_volts) {
    analog_signal_bank_.set_voltage(channel, voltage_volts);
}

void VioSpice::set_external_voltages(std::span<const u32> external_ids, std::span<const double> voltages) {
    const auto count = std::min(external_ids.size(), voltages.size());
    for (size_t i = 0; i < count; ++i) {
        set_external_voltage_to_digital(external_ids[i], voltages[i]);
    }
}

void VioSpice::set_external_voltage_to_digital(u32 external_id, double voltage) {
    if (!pin_map_ || !std::isfinite(voltage)) return;
    auto mapping = pin_map_->get_mapping_by_external(external_id);
    if (!mapping) return;

    const double vcc = bus_.device().operating_voltage_v;
    if (!std::isfinite(vcc) || vcc <= 0.0) return;
    const double clamped = (voltage < 0.0) ? 0.0 : (voltage > vcc) ? vcc : voltage;
    const double normalized = clamped / vcc;

    auto it = port_map_.find(mapping->port_name);
    if (it != port_map_.end()) {
        it->second->set_input_voltage(mapping->bit_index, normalized);
    }
}

void VioSpice::set_operating_voltage(double vcc) {
    if (!std::isfinite(vcc) || vcc <= 0.0) return;
    bus_.device().operating_voltage_v = vcc;

    for (auto& p : owned_peripherals_) {
        IoPeripheral* ptr = p.get();
        if (auto* adc8x = dynamic_cast<Adc8x*>(ptr)) {
            adc8x->set_vdd(vcc);
        } else if (auto* ac8x = dynamic_cast<Ac8x*>(ptr)) {
            ac8x->set_vdd(vcc);
        } else if (auto* zcd = dynamic_cast<Zcd*>(ptr)) {
            zcd->set_vdd(vcc);
        } else if (auto* opamp = dynamic_cast<Opamp*>(ptr)) {
            opamp->set_vdd(vcc);
        } else if (auto* dac = dynamic_cast<Dac*>(ptr)) {
            dac->set_vref(vcc);
        } else if (auto* dac8x = dynamic_cast<Dac8x*>(ptr)) {
            dac8x->set_vref(vcc);
        } else if (auto* xdac = dynamic_cast<XmegaDac*>(ptr)) {
            xdac->set_vref(vcc);
        } else if (auto* adc = dynamic_cast<Adc*>(ptr)) {
            adc->set_vref(vcc);
        }
    }
}

std::vector<PinStateChange> VioSpice::consume_pin_changes() {
    std::vector<PinStateChange> changes = std::move(pending_pin_changes_);
    pending_pin_changes_.clear();
    return changes;
}

std::vector<PinStateChange> VioSpice::consume_pin_changes(size_t max_count) {
    if (max_count == 0 || pending_pin_changes_.empty()) {
        return {};
    }
    if (max_count >= pending_pin_changes_.size()) {
        return consume_pin_changes();
    }
    std::vector<PinStateChange> changes(
        pending_pin_changes_.begin(),
        pending_pin_changes_.begin() + static_cast<std::ptrdiff_t>(max_count));
    pending_pin_changes_.erase(
        pending_pin_changes_.begin(),
        pending_pin_changes_.begin() + static_cast<std::ptrdiff_t>(max_count));
    return changes;
}

std::optional<u32> VioSpice::get_external_id(std::string_view port_name, u8 bit_index) const {
    if (pin_map_) return pin_map_->get_external_id(port_name, bit_index);
    return std::nullopt;
}

std::vector<double> VioSpice::get_analog_outputs() {
    std::vector<double> results;
    results.reserve(dacs_.size() + dac8xs_.size() + xmega_dacs_.size() * 2);
    for (auto* dac : dacs_) {
        results.push_back(dac->output_voltage());
    }
    for (auto* dac : dac8xs_) {
        results.push_back(dac->output_voltage());
    }
    for (auto* dac : xmega_dacs_) {
        results.push_back(dac->ch0_voltage());
        results.push_back(dac->ch1_voltage());
    }
    return results;
}

void VioSpice::step_duration(double seconds) {
    if (!std::isfinite(seconds) || seconds <= 0.0) return;
    if (cpu_.state() == CpuState::halted || cpu_.state() == CpuState::paused) return;
    if (has_frequency_override_ && std::isfinite(frequency_) && frequency_ > 0.0) {
        cycle_accumulator_ += seconds * frequency_;
        if (!std::isfinite(cycle_accumulator_)) {
            cycle_accumulator_ = 0.0;
            return;
        }
        if (cycle_accumulator_ >= 1.0) {
            const double max_u64 = static_cast<double>(std::numeric_limits<u64>::max());
            const u64 budget = (cycle_accumulator_ >= max_u64)
                ? std::numeric_limits<u64>::max()
                : static_cast<u64>(cycle_accumulator_);
            const u64 cycles_before = cpu_.cycles();
            cpu_.run(budget);
            const u64 executed = cpu_.cycles() - cycles_before;
            cycle_accumulator_ -= static_cast<double>(executed);
        }
    } else {
        cpu_.run_duration(seconds);
    }
    if (hc05_enabled_) {
        hc05_ms_accumulator_ += seconds * 1000.0;
        if (!std::isfinite(hc05_ms_accumulator_)) {
            hc05_ms_accumulator_ = 0.0;
        } else if (hc05_ms_accumulator_ >= 1.0) {
            const u32 whole_ms = (hc05_ms_accumulator_ >= static_cast<double>(std::numeric_limits<u32>::max()))
                ? std::numeric_limits<u32>::max()
                : static_cast<u32>(hc05_ms_accumulator_);
            hc05_.tick_ms(whole_ms);
            hc05_ms_accumulator_ -= static_cast<double>(whole_ms);
        }
    }
    bridge_hc05();
}

void VioSpice::enable_hc05() {
    hc05_enabled_ = true;
}

void VioSpice::bridge_hc05() {
    if (!hc05_enabled_) return;
    u16 data;
    auto consume = [&](auto* u) -> bool {
        if (!u) return false;
        return u->consume_transmitted_byte(data);
    };
    auto inject = [&](auto* u, u16 d) {
        if (u) u->inject_received_byte(static_cast<u8>(d));
    };
    while (consume(uart0_) || consume(uart8x0_))
        hc05_.rx_byte(static_cast<u8>(data & 0xFF));
    while (hc05_.has_tx_byte()) {
        data = hc05_.read_tx_byte();
        inject(uart0_, data);
        if (!uart0_) inject(uart8x0_, data);
        if (hc05_pty_fd_ >= 0) {
            u8 b = static_cast<u8>(data & 0xFF);
            [[maybe_unused]] auto bytes_written = ::write(hc05_pty_fd_, &b, 1);
        }
    }
    while (hc05_.has_external_data()) {
        data = hc05_.read_injected_byte();
        inject(uart0_, data);
        if (!uart0_) inject(uart8x0_, data);
    }
}

void VioSpice::tick_timer2_async(u64 ticks) {
    if (timer2_) timer2_->tick_async(ticks);
}

void VioSpice::reset() {
    cycle_accumulator_ = 0.0;
    hc05_ms_accumulator_ = 0.0;
    pending_pin_changes_.clear();
    pcint_shared_state_.pcicr = 0U;
    pcint_shared_state_.pcifr = 0U;
    cpu_.reset();
    pin_mux_.reset();
    for (auto& p : owned_peripherals_) {
        p->reset();
    }
}

void VioSpice::set_frequency(double hz) {
    if (std::isfinite(hz) && hz > 0.0) {
        frequency_ = hz;
        has_frequency_override_ = true;
    } else if (std::isfinite(hz) && hz <= 0.0) {
        has_frequency_override_ = false;
    }
}

void VioSpice::set_quantum(u64 cycles) {
    quantum_ = cycles;
}

PinLevel VioSpice::get_pin_level(u32 external_id) const noexcept {
    if (!pin_map_) return PinLevel::low;
    auto mapping = pin_map_->get_mapping_by_external(external_id);
    if (!mapping) return PinLevel::low;
    auto state = pin_mux_.get_state_by_address(mapping->pin_address, mapping->bit_index);
    return state.drive_level ? PinLevel::high : PinLevel::low;
}

void VioSpice::set_ircom_output_pin(u32 external_id) {
    if (!pin_map_) return;
    auto mapping = pin_map_->get_mapping_by_external(external_id);
    if (!mapping) return;
    for (auto& owned : owned_peripherals_) {
        if (!owned) continue;
        auto* ircom = dynamic_cast<Ircom*>(owned.get());
        if (!ircom) continue;
        if (mapping->port_name.size() >= 5) {
            u8 port_letter = static_cast<u8>(mapping->port_name[4] - 'A');
            ircom->set_output_pin(port_letter, mapping->bit_index);
        }
        return;
    }
}

static u32 parse_addr(const std::string& s) {
    if (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0) {
        try { return std::stoul(s, nullptr, 16); } catch (...) { return 0; }
    }
    try { return std::stoul(s, nullptr, 10); } catch (...) { return 0; }
}

std::string VioSpice::execute_debug_command(std::string_view command_str) {
    std::string s(command_str);
    // Trim
    s.erase(0, s.find_first_not_of(" \t\r\n"));
    s.erase(s.find_last_not_of(" \t\r\n") + 1);
    if (s.empty()) return "";

    std::vector<std::string> tokens;
    std::istringstream iss(s);
    std::string tok;
    while (iss >> tok) tokens.push_back(tok);

    if (tokens.empty()) return "";
    const auto& cmd = tokens[0];

    if (cmd == "regs" || cmd == "r") {
        auto snap = cpu_.snapshot();
        std::stringstream ss;
        ss << "=== Registers ===\n";
        for (int row = 0; row < 4; ++row) {
            ss << "  ";
            for (int col = 0; col < 8; ++col) {
                int idx = row * 8 + col;
                ss << "R" << std::dec << idx << "=";
                ss << "0x" << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(snap.gpr[idx]) << "  ";
            }
            ss << "\n";
        }
        ss << "  PC=0x" << std::hex << snap.program_counter
           << "  SP=0x" << std::hex << snap.stack_pointer
           << "  SREG=0x" << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(snap.sreg) << " (";
        constexpr const char* flag_names = "CZNVSH TI";
        for (int i = 0; i < 8; ++i) {
            if (snap.sreg & (1 << i)) {
                ss << flag_names[i];
            } else {
                ss << '-';
            }
            if (i == 4) ss << ' ';
        }
        ss << ")\n";
        ss << "  Cycles: " << std::dec << snap.cycles << "  State: ";
        switch (snap.state) {
            case CpuState::running:  ss << "Running"; break;
            case CpuState::halted:   ss << "Halted"; break;
            case CpuState::sleeping: ss << "Sleeping"; break;
            case CpuState::paused:   ss << "Paused"; break;
        }
        ss << "\n";
        return ss.str();
    }
    
    if (cmd == "pins") {
        std::stringstream ss;
        ss << "=== Pin States ===\n";
        for (auto* port : ports_) {
            char port_letter = '\0';
            auto n = port->name();
            if (!n.empty()) port_letter = static_cast<char>(n.back());

            u8 port_idx = port_letter >= 'A' ? static_cast<u8>(port_letter - 'A') : 0xFF;
            u8 ddr = port->ddr_register();
            u8 prt = port->port_register();

            ss << "  PORT" << port_letter
               << "  DDR=0x" << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(ddr)
               << "  PORT=0x" << static_cast<int>(prt) << std::dec
               << "  ";
            for (int b = 7; b >= 0; --b) {
                if (port_idx == 0xFF) {
                    ss << "?";
                    continue;
                }
                auto ps = pin_mux_.get_state(port_idx, static_cast<u8>(b));
                if (ps.is_output) {
                    ss << (ps.drive_level ? "1" : "0");
                } else {
                    ss << "z";
                }
            }
            ss << "\n";
        }
        return ss.str();
    }

    if (cmd == "mem" || cmd == "x") {
        u16 addr = 0;
        int count = 16;
        if (tokens.size() > 1) {
            addr = static_cast<u16>(parse_addr(tokens[1]));
        }
        if (tokens.size() > 2) {
            try { count = std::stoi(tokens[2]); } catch (...) {}
            if (count < 1) count = 16;
            if (count > 1024) count = 1024;
        }

        std::stringstream ss;
        ss << "=== Memory (0x" << std::hex << addr << std::dec << ") ===\n";
        for (int i = 0; i < count; i += 16) {
            u16 line_addr = static_cast<u16>(addr + i);
            ss << "  0x" << std::hex << std::setw(4) << std::setfill('0') << line_addr << ": ";

            for (int j = 0; j < 16 && (i + j) < count; ++j) {
                u8 val = bus_.read_data(static_cast<u16>(line_addr + j));
                ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(val) << " ";
            }
            int remaining = count - i;
            if (remaining < 16) {
                for (int k = remaining; k < 16; ++k) ss << "   ";
            }
            ss << " ";
            for (int j = 0; j < 16 && (i + j) < count; ++j) {
                u8 val = bus_.read_data(static_cast<u16>(line_addr + j));
                ss << (val >= 32 && val < 127 ? static_cast<char>(val) : '.');
            }
            ss << "\n";
        }
        return ss.str();
    }

    if (cmd == "disasm" || cmd == "d") {
        u32 start_addr = cpu_.program_counter();
        int count = 8;
        if (tokens.size() > 1) {
            start_addr = parse_addr(tokens[1]);
        }
        if (tokens.size() > 2) {
            try { count = std::stoi(tokens[2]); } catch (...) {}
            if (count < 1) count = 8;
            if (count > 256) count = 256;
        }

        auto flash = bus_.flash_words();
        u32 pc = cpu_.program_counter();
        std::stringstream ss;
        ss << "=== Disassembly (0x" << std::hex << start_addr << std::dec << ") ===\n";

        u32 addr = start_addr;
        for (int i = 0; i < count; ++i) {
            if (addr >= flash.size()) {
                ss << "  (end of flash)\n";
                break;
            }
            u16 opcode = flash[addr];
            std::string_view mnemonic = AvrCpu::lookup_mnemonic(opcode);
            u8 wsize = AvrCpu::classify_word_size(opcode);

            char hexbuf[64];
            std::snprintf(hexbuf, sizeof(hexbuf), "  0x%04X:  %04X  ", static_cast<unsigned>(addr), static_cast<unsigned>(opcode));
            ss << hexbuf << std::left << std::setw(12) << std::setfill(' ') << mnemonic;

            if (wsize == 2 && addr + 1 < flash.size()) {
                u16 opcode2 = flash[addr + 1];
                std::snprintf(hexbuf, sizeof(hexbuf), " %04X", static_cast<unsigned>(opcode2));
                ss << hexbuf;
            } else if (wsize == 2) {
                ss << " ????";
            }

            if (addr == pc) {
                ss << "  <-- PC";
            }
            ss << "\n";

            addr += wsize;
        }
        return ss.str();
    }

    if (cmd == "stats" || cmd == "status") {
        auto snap = cpu_.snapshot();
        double ipc = snap.instructions_executed > 0
            ? static_cast<double>(snap.cycles) / static_cast<double>(snap.instructions_executed)
            : 0.0;

        const u64 active_cycles = (snap.cycles >= snap.sleep_cycles)
                                      ? (snap.cycles - snap.sleep_cycles)
                                      : 0;
        std::stringstream ss;
        ss << "=== Execution Statistics ===\n"
           << "  Cycles:       " << snap.cycles << "\n"
           << "  Instructions: " << snap.instructions_executed << "\n"
           << "  IPC:          " << ipc << "\n"
           << "  Sleep cycles: " << snap.sleep_cycles << "\n"
           << "  Active cycles:" << active_cycles << "\n";
        return ss.str();
    }

    if (cmd == "help" || cmd == "h") {
        std::stringstream ss;
        ss << "Available commands:\n"
           << "  regs / r                  Show registers\n"
           << "  pins                      Show pin states\n"
           << "  mem <addr> [count] / x    Examine memory (hex dump)\n"
           << "  disasm [addr] [count] / d Disassemble flash instructions\n"
           << "  stats / status            Show execution stats\n"
           << "  help / h                  Show this help text\n";
        return ss.str();
    }

    return "Unknown command: " + cmd + "\n";
    }

VioSpice::Snapshot VioSpice::save_snapshot() const {
    Snapshot snap;
    snap.cpu = cpu_.snapshot();

    // Save the full data space (GPRs + I/O + SRAM)
    auto ds = bus_.data_space();
    snap.data_space_copy.assign(ds.begin(), ds.end());

    // Save pending pin changes
    snap.pending_pin_changes = pending_pin_changes_;
    snap.cycle_accumulator = cycle_accumulator_;
    snap.cycles = cpu_.cycles();
    snap.state = cpu_.state();
    snap.pcint_pcicr = pcint_shared_state_.pcicr;
    snap.pcint_pcifr = pcint_shared_state_.pcifr;

    return snap;
}

void VioSpice::restore_snapshot(const Snapshot& snap) {
    // Validate exact data space size and invariants before mutating state
    auto ds = bus_.data_space();
    if (snap.data_space_copy.size() != ds.size()) {
        return;
    }
    if (!std::isfinite(snap.cycle_accumulator) || snap.cycle_accumulator < 0.0) {
        return;
    }
    const u32 flash_words = bus_.flash_size_words();
    if (flash_words > 0 && snap.cpu.program_counter >= flash_words) {
        return;
    }

    // Restore CPU registers via individual setters
    cpu_.set_program_counter(snap.cpu.program_counter);
    cpu_.set_stack_pointer(snap.cpu.stack_pointer);
    cpu_.set_sreg(snap.cpu.sreg);
    for (u8 i = 0; i < kRegisterFileSize; ++i) {
        cpu_.write_register(i, snap.cpu.gpr[i]);
    }
    cpu_.set_state(snap.state);

    // Restore all data space (GPRs + I/O + SRAM).
    std::memcpy(ds.data(), snap.data_space_copy.data(), ds.size());

    // Restore pending pin changes, PCINT shared state, cycle accumulator, and CPU cycles
    pending_pin_changes_ = snap.pending_pin_changes;
    pcint_shared_state_.pcicr = snap.pcint_pcicr;
    pcint_shared_state_.pcifr = snap.pcint_pcifr;
    cycle_accumulator_ = snap.cycle_accumulator;
    cpu_.set_cycles(snap.cycles);

    // Restore the clock domains bitmask so peripherals tick correctly
    cpu_.set_interrupt_check_interval(64);
}

} // namespace vioavr::core
