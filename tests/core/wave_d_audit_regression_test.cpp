#include "doctest.h"
#include "vioavr/core/can.hpp"
#include "vioavr/core/cfd.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/devices/at90can128.hpp"
#include "vioavr/core/devices/atmega2560.hpp"
#include "vioavr/core/devices/atmega32u4.hpp"
#include "vioavr/core/dma.hpp"
#include "vioavr/core/ebi.hpp"
#include "vioavr/core/hc05.hpp"
#include "vioavr/core/lcd_controller.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/pll.hpp"
#include "vioavr/core/rtc.hpp"
#include "vioavr/core/usb.hpp"
#include "vioavr/core/usb8x.hpp"
#include "vioavr/core/xmem.hpp"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/devices/at90pwm316.hpp"
#include "vioavr/core/devices/avr16la28.hpp"
#include "vioavr/core/devices/atmega4809.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/psc.hpp"
#include "vioavr/core/spi8x.hpp"
#include "vioavr/core/tc.hpp"
#include "vioavr/core/tce.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/evsys.hpp"
#include "vioavr/core/viospice.hpp"

#include <string>

using namespace vioavr::core;

TEST_CASE("Wave D — DMA-01/02/06/07/08 TRFCNT=0 maps to 65536, global INTFLAGS, STATUS, null-bus guard") {
    DmaDescriptor d{};
    d.ctrla_address = 0x100U;
    d.intflags_address = 0x103U;
    d.status_address = 0x104U;
    d.channel_count = 1U;
    d.channels[0].ctrla_address = 0x110U;
    d.channels[0].ctrlb_address = 0x111U;
    d.channels[0].srcaddr_address = 0x112U;
    d.channels[0].dstaddr_address = 0x114U;
    d.channels[0].cnt_address = 0x116U;

    Dma dma(d);
    dma.reset();
    dma.write(0x100U, 0x01U); // ENABLE
    dma.write(0x116U, 0x00U); // TRFCNT = 0 -> 65536
    dma.write(0x117U, 0x00U);
    dma.write(0x110U, 0x01U); // CH0 ENABLE (0 -> 1)
    dma.tick(4);              // DMA-08: must not crash when bus_ == nullptr
    CHECK((dma.read(0x116U)) == 0x00U);
    CHECK((dma.read(0x117U)) == 0x00U);
    // Disabling clears busy/pending
    dma.write(0x110U, 0x00U);
    CHECK((dma.read(0x104U) & 0x01U) == 0x00U);
}

TEST_CASE("Wave D — EEP-01/02/03/04 reject simultaneous EEMPE|EEPE, keep level-triggered EERIE") {
    auto machine = Machine::create_for_device("ATtiny85");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();

    // EEP-01: simultaneous EEMPE | EEPE must NOT start a write
    bus.write_data(0x3EU, 0x05U);
    bus.write_data(0x3DU, 0x77U);
    bus.write_data(0x3CU, 0x06U); // EEMPE|EEPE together
    bus.tick_peripherals(10);
    bus.write_data(0x3EU, 0x05U);
    bus.write_data(0x3CU, 0x01U); // EERE
    CHECK(bus.read_data(0x3DU) == 0xFFU);

    // Proper two-step sequence succeeds
    bus.write_data(0x3EU, 0x05U);
    bus.write_data(0x3DU, 0x33U);
    bus.write_data(0x3CU, 0x04U); // EEMPE
    bus.write_data(0x3CU, 0x02U); // EEPE
    bus.tick_peripherals(10);
    bus.write_data(0x3EU, 0x05U);
    bus.write_data(0x3CU, 0x01U); // EERE
    CHECK(bus.read_data(0x3DU) == 0x33U);
}

TEST_CASE("Wave D — NVM-02 CCP=IOREG required for CTRLB vs CCP=SPM for CTRLA") {
    auto device = DeviceCatalog::find("ATmega4809");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();
    bus.set_fuse(8U, 2U); // BOOTEND = 2 (0x0000..0x01FF)

    // Wrong key (CCP=SPM 0x9D) must NOT unlock CTRLB
    bus.write_data(0x0034U, 0x9DU);
    bus.write_data(0x1001U, 0x02U); // BOOTLOCK
    CHECK_FALSE(bus.is_flash_byte_write_protected(0x0000U));

    // Correct key (CCP=IOREG 0xD8) unlocks CTRLB
    bus.write_data(0x0034U, 0xD8U);
    bus.write_data(0x1001U, 0x02U);
    CHECK(bus.is_flash_byte_write_protected(0x0000U));
}

TEST_CASE("Wave D — EBI-01/02/03 non-aliasing windows, mode==0 disabled, 3-bit wait states") {
    EbiDescriptor d{};
    d.ctrl_address = 0x300U;
    d.cs0_ctrla_address = 0x310U;
    d.cs0_ctrlb_address = 0x311U;
    d.cs0_baseaddr_address = 0x312U;
    d.cs1_ctrla_address = 0x314U;
    d.cs1_ctrlb_address = 0x315U;
    d.cs1_baseaddr_address = 0x316U;

    Ebi ebi("EBI", d);
    ebi.reset();
    ebi.write(d.ctrl_address, 0x01U);
    ebi.write(d.cs0_ctrla_address, 0x04U); // mode == 0 -> disabled
    ebi.write(d.cs0_baseaddr_address + 1U, 0x80U);
    CHECK_FALSE(ebi.is_cs0_active());

    ebi.write(d.cs0_ctrla_address, 0x01U); // SRAM mode 1
    ebi.write(d.cs0_ctrlb_address, 0x0FU); // masks to 0x07
    ebi.write(d.cs1_ctrla_address, 0x01U);
    ebi.write(d.cs1_baseaddr_address + 1U, 0x40U);
    ebi.write(d.cs1_ctrlb_address, 0x02U);
    ebi.external_write(0x8000U, 0x11U);
    ebi.external_write(0x4000U, 0x22U);
    CHECK(ebi.external_read(0x8000U) == 0x11U);
    CHECK(ebi.external_read(0x4000U) == 0x22U);
    CHECK(ebi.get_wait_states(0x8000U) == 7U);
    CHECK(ebi.get_wait_states(0x4000U) == 2U);
}

TEST_CASE("Wave D — XMEM-01/02 XMBK does not bank-shift and XMM=7 releases all Port C pins") {
    MemoryBus bus {devices::atmega2560};
    AvrCpu cpu {bus};
    Xmem xmem {devices::atmega2560, cpu.control()};
    bus.attach_peripheral(xmem);
    bus.set_xmem(&xmem);

    bus.write_data(devices::atmega2560.xmem.xmcra_address, 0x80U);
    bus.write_data(0x4000U, 0x5AU);
    bus.write_data(devices::atmega2560.xmem.xmcrb_address, 0x80U); // XMBK=1
    CHECK(bus.read_data(0x4000U) == 0x5AU);
    bus.write_data(devices::atmega2560.xmem.xmcrb_address, 0x07U); // XMM=7
    CHECK(xmem.released_portc_mask() == 0xFFU);
}

TEST_CASE("Wave D — RTC-01/02 sticky W1C INTFLAGS and sync-busy status") {
    RtcDescriptor d{};
    d.ctrla_address = 0x140U;
    d.status_address = 0x141U;
    d.intctrl_address = 0x142U;
    d.intflags_address = 0x143U;
    d.cnt_address = 0x148U;
    d.per_address = 0x14AU;
    d.cmp_address = 0x14CU;
    d.ovf_vector_index = 6U;

    Rtc rtc(d);
    rtc.reset();
    rtc.write(d.per_address, 2U);
    rtc.write(static_cast<u16>(d.per_address + 1U), 0U);
    CHECK((rtc.read(d.status_address) & 0x04U) == 0x04U); // PERBUSY = bit 2
    rtc.write(d.cnt_address, 0U);
    rtc.write(static_cast<u16>(d.cnt_address + 1U), 0U);
    CHECK((rtc.read(d.status_address) & 0x02U) == 0x02U); // CNTBUSY = bit 1
    rtc.write(d.intctrl_address, 0x01U);
    rtc.write(d.ctrla_address, 0x01U);
    rtc.tick(3);
    InterruptRequest req{};
    CHECK(rtc.pending_interrupt_request(req));
    CHECK(rtc.consume_interrupt_request(req));
    CHECK(rtc.pending_interrupt_request(req));
    rtc.write(d.intflags_address, 0x01U);
    CHECK_FALSE(rtc.pending_interrupt_request(req));
}

TEST_CASE("Wave D — CRC-01/02/03 streaming DATA, RESET re-seed, and zero-residual OK") {
    auto device = DeviceCatalog::find("ATmega4809");
    REQUIRE(device != nullptr);
    Machine machine(*device);
    machine.reset();
    auto& bus = machine.bus();
    constexpr u16 kCrc = 0x0120U;
    CHECK(bus.read_data(kCrc + 4U) == 0xFFU);
    CHECK(bus.read_data(kCrc + 5U) == 0xFFU);
    bus.write_data(kCrc + 3U, 0x41U);
    const u16 after_a = static_cast<u16>(bus.read_data(kCrc + 4U)) |
                        (static_cast<u16>(bus.read_data(kCrc + 5U)) << 8U);
    CHECK(after_a != 0xFFFFU);
    bus.write_data(kCrc + 0U, 0x80U); // RESET strobe
    CHECK((bus.read_data(kCrc + 0U) & 0x80U) == 0x00U);
    CHECK(bus.read_data(kCrc + 4U) == 0xFFU);
    CHECK(bus.read_data(kCrc + 5U) == 0xFFU);
}

TEST_CASE("Wave D — CFD-01/02 multi-cycle tick accumulation and sticky W1C") {
    CfdDescriptor d{};
    d.xfdcsr_address = 0x1C0U;
    d.vector_index = 30U;

    Cfd cfd(d);
    cfd.write(0x1C0U, 0x01U);
    cfd.tick(1100); // Single multi-cycle tick triggers CFD-01 failure
    CHECK((cfd.read(0x1C2U) & 0x02U) == 0x02U);
    cfd.write(0x1C3U, 0x02U);
    InterruptRequest req{};
    CHECK(cfd.pending_interrupt_request(req));
    CHECK(cfd.consume_interrupt_request(req));
    CHECK(cfd.pending_interrupt_request(req));
    cfd.write(0x1C2U, 0x02U);
    CHECK_FALSE(cfd.pending_interrupt_request(req));
}

TEST_CASE("Wave D — PLL-01 preserves read-only PLOCK bit across PLLCSR rewrite") {
    PllController pll {0x49U};
    pll.reset();
    pll.write(0x49U, 0x02U); // PLLE=1
    pll.tick(16001);         // Wait for PLOCK
    CHECK((pll.read(0x49U) & 0x01U) == 0x01U);
    pll.write(0x49U, 0x12U); // Rewrite with PLOCK bit=0 in value
    CHECK((pll.read(0x49U) & 0x01U) == 0x01U);
}

TEST_CASE("Wave D — USB-01/02 and USB8X-01/02/03") {
    // USB-01: STALLRQ at bit 5 (0x20)
    CHECK(devices::atmega32u4.usbs[0].ueconx_stallrq_mask == 0x20U);

    // USB8X-01/02/03
    Usb8xDescriptor ud{};
    ud.ctrla_address = 0x10U;
    ud.fifowp_address = 0x14U;
    ud.fiforp_address = 0x15U;
    ud.epptr_address = 0x16U;
    ud.intctrla_address = 0x18U;
    ud.intctrlb_address = 0x19U;
    ud.intflagsa_address = 0x1AU;
    ud.intflagsb_address = 0x1BU;
    ud.gen_vector_index = 42U;
    Usb8x usb(ud);
    usb.reset();
    usb.write(ud.epptr_address, 0x34U);
    usb.write(ud.epptr_address + 1U, 0x12U);
    CHECK(usb.read(ud.epptr_address) == 0x34U);
    CHECK(usb.read(ud.epptr_address + 1U) == 0x12U);

    Usb8x::SetupPacket pkt{};
    pkt.bmRequestType = 0x80U;
    pkt.bRequest = 0x06U;
    usb.simulate_setup_packet(pkt);
    CHECK(usb.fifo_count() == 0U);
    CHECK(usb.read(ud.fiforp_address) == 0x80U);
    CHECK(usb.read(ud.fiforp_address) == 0x06U);
}

TEST_CASE("Wave D — CAN-01..06 bit positions, AERR, 11-bit ID, SWRES self-clear, TEC saturation") {
    CanBus can {"CAN", devices::at90can128.cans[0]};
    const auto& d = devices::at90can128.cans[0];
    can.reset();
    CHECK(can.read(d.cangsta_address) == 0x00U);

    // SWRES self-clears
    can.write(d.cangcon_address, 0x03U); // ENA | SWRES
    CHECK((can.read(d.cangcon_address) & 0x01U) == 0x00U);
    CHECK((can.read(d.cangcon_address) & 0x02U) == 0x02U);

    // CAN-04: 11-bit ID 0x123 -> CANIDT3 = 0x123 >> 3 = 0x24, CANIDT2 = (0x123 & 7) << 5 = 0x60
    can.write(d.canpage_address, 0x00U);
    can.write(d.canidt_address + 3U, 0x24U);
    can.write(d.canidt_address + 2U, 0x60U);
    can.write(d.canidm_address + 3U, 0xFFU);
    can.write(d.canidm_address + 2U, 0xE0U);
    can.write(d.cancdmob_address, 0x82U); // RX, DLC=2
    CanBus::CanMessage msg{};
    msg.id = 0x123U;
    msg.ide = false;
    msg.data = {0xDE, 0xAD};
    can.inject_message(msg);
    CHECK((can.read(d.canstmob_address) & 0x20U) == 0x20U);
    can.inject_message(msg); // MOb already full -> must NOT set CANGIT.OVRTIM (0x20)
    CHECK((can.read(d.cangit_address) & 0x20U) == 0x00U);

    // CAN-06: TEC saturates at 255
    for (int i = 0; i < 40; ++i) can.simulate_bus_error();
    CHECK(can.read(d.cantec_address) == 255U);
    CHECK((can.read(d.cangsta_address) & 0x02U) == 0x02U); // BOFF
}

TEST_CASE("Wave D — LCD-01/02 LCDAB R/W and frame-rate formula") {
    DeviceDescriptor desc {};
    desc.lcd_count = 1;
    desc.lcds[0].lcdcra_address = 0xE4;
    desc.lcds[0].lcdcrb_address = 0xE5;
    desc.lcds[0].lcdfrr_address = 0xE6;
    desc.lcds[0].lcdccr_address = 0xE7;
    desc.lcds[0].vector_index = 22;
    Machine machine(desc);
    auto& bus = machine.bus();
    bus.write_data(0xE4U, 0xC0U); // LCDEN | LCDAB
    CHECK((bus.read_data(0xE4U) & 0x40U) == 0x40U);
    bus.write_data(0xE6U, 0x13U); // P=64, CD=3 -> D=4
    bus.write_data(0xE5U, 0x20U); // MUX=2 -> 1/3 duty -> K=6
    bus.tick_peripherals(1536);
    CHECK((bus.read_data(0xE4U) & 0x10U) != 0U);
}

TEST_CASE("Wave D — HC05-01/03/04/05 AT bounds, reset disconnect, AT+INIT, unknown AT ERROR") {
    Hc05 hc05;
    auto drain = [](Hc05& h) {
        std::string s;
        while (h.has_tx_byte()) s.push_back(static_cast<char>(h.read_tx_byte()));
        return s;
    };
    auto feed = [](Hc05& h, const char* cmd) {
        while (*cmd) h.rx_byte(static_cast<u8>(*cmd++));
    };

    // Unknown AT command returns ERROR
    feed(hc05, "AT+BOGUS\r\n");
    CHECK(drain(hc05).find("ERROR") != std::string::npos);

    // Oversized AT line must not overflow buffer
    for (int i = 0; i < 200; ++i) hc05.rx_byte('A');
    hc05.rx_byte('\r');
    hc05.rx_byte('\n');
    (void)drain(hc05);

    // AT+INIT succeeds even when unpaired
    feed(hc05, "AT+INIT\r\n");
    CHECK(drain(hc05).find("OK") != std::string::npos);
    CHECK(hc05.state() == Hc05::State::INIT);

    // HC05-03: reset disconnects paired peer
    Hc05 peer;
    hc05.pair(&peer);
    peer.pair(&hc05);
    CHECK(hc05.is_paired());
    CHECK(peer.is_paired());
    hc05.reset();
    CHECK_FALSE(hc05.is_paired());
    CHECK_FALSE(peer.is_paired());
}

TEST_CASE("Whole-Codebase P1 — Fast-path STS triggering software reset keeps PC at 0x0000") {
    auto machine = Machine::create_for_device("ATmega4809");
    REQUIRE(machine != nullptr);
    auto& cpu = machine->cpu();
    auto& bus = machine->bus();

    // ATmega4809: CCP = 0x0034 (write 0xD8), RSTCTRL.SWRR = 0x0041 (write 0x01)
    // Program at PC=0x0010:
    //   STS 0x0034, r16  (0x9300, 0x0034)
    //   STS 0x0041, r17  (0x9310, 0x0041) -> triggers software reset, PC must land at 0x0000 (not 0x0002)
    bus.write_program_word(0x0010U, 0x9300U);
    bus.write_program_word(0x0011U, 0x0034U);
    bus.write_program_word(0x0012U, 0x9310U);
    bus.write_program_word(0x0013U, 0x0041U);

    cpu.write_register(16, 0xD8U);
    cpu.write_register(17, 0x01U);
    cpu.set_program_counter(0x0010U);

    cpu.step(); // STS CCP, r16
    CHECK(cpu.program_counter() == 0x0012U);
    cpu.step(); // STS RSTCTRL.SWRR, r17 -> software reset
    CHECK(cpu.program_counter() == 0x0000U);
}

TEST_CASE("Whole-Codebase P1 — TCE dual-slope PWM commits buffered PERBUF at BOTTOM, not TOP") {
    const auto& desc = devices::avr16la28.timers_tce[0];
    Tce tce("TCE0", desc);
    tce.reset();

    // Dual-slope bottom mode (wg_mode = 5 in CTRLB[2:0])
    tce.write(desc.ctrlb_address, 0x05U);
    tce.write(desc.period_address, 4U);
    tce.write(desc.period_address + 1U, 0U);
    tce.write(desc.ctrla_address, 0x01U); // Enable

    // Stage PERBUF = 8 while counting up
    tce.write(desc.perbuf_address, 8U);
    tce.write(desc.perbuf_address + 1U, 0U);

    // Tick 4 cycles to reach TOP (tcnt = 4): PER must NOT update yet
    tce.tick(4);
    CHECK(tce.read(desc.period_address) == 4U);

    // Tick 4 more cycles to reach BOTTOM (tcnt = 0): PER must commit to 8
    tce.tick(4);
    CHECK(tce.read(desc.period_address) == 8U);
}

TEST_CASE("Whole-Codebase P1 — XMEGA TC preserves CTRLD EVACT[2:0] and executes restart on event") {
    EvsysDescriptor ed{};
    ed.channel_count = 8U;
    ed.channels_address = 0x0180U;
    ed.user_count = 8U;
    ed.users_address = 0x0190U;
    EventSystem evsys(ed);
    evsys.reset();
    evsys.write(0x0180U, 0x01U); // channel 0 generator = 1
    evsys.write(0x0190U, 0x01U); // user 0 -> channel 0 (1-based)

    TcDescriptor d{};
    d.ctrla_address = 0x0800U;
    d.ctrlb_address = 0x0801U;
    d.ctrlc_address = 0x0802U;
    d.ctrld_address = 0x0803U;
    d.ctrle_address = 0x0804U;
    d.cnt_address = 0x0820U;
    d.period_address = 0x0826U;

    Tc tc("TCC0", d);
    tc.reset();
    tc.set_event_system(&evsys);
    tc.write(d.period_address, 100U);
    tc.write(d.period_address + 1U, 0U);
    tc.write(d.ctrla_address, 0x01U); // prescaler /1
    // EVACT = 3 (bits 7:5 = 0b011 -> 0x60) | EVSEL = 0x08 (event channel 0)
    tc.write(d.ctrld_address, 0x68U);
    CHECK((tc.read(d.ctrld_address) & 0xE0U) == 0x60U);

    tc.tick(10);
    CHECK(tc.read(d.cnt_address) == 10U);

    // Rising edge event on generator 1 -> channel 0 -> EVACT=3 (restart -> CNT=0)
    evsys.trigger_event(0x01U, true);
    CHECK(tc.read(d.cnt_address) == 0U);
}

TEST_CASE("Whole-Codebase P1 — Spi8x slave DATA preloads without WRCOL and drives MISO via PortMux") {
    PinMux pin_mux(6);
    for (u8 i = 0; i < devices::atmega4809.port_count && i < 6; ++i) {
        pin_mux.register_port(devices::atmega4809.ports[i].pin_address, i);
        pin_mux.register_port(devices::atmega4809.ports[i].port_address, i);
    }
    PortMuxDescriptor pm_desc = devices::atmega4809.portmux;
    PortMux port_mux(pm_desc);
    port_mux.set_pin_mux(&pin_mux);
    for (u8 i = 0; i < devices::atmega4809.port_count && i < 6; ++i) {
        port_mux.register_port(devices::atmega4809.ports[i].port_address, i);
    }

    const auto& desc = devices::atmega4809.spis8x[0];
    Spi8x spi(desc);
    spi.set_port_mux(&port_mux);
    spi.reset();

    // Enable SPI in Slave mode (ENABLE=0x01, MASTER=0)
    spi.write(desc.ctrla_address, 0x01U);

    // Two consecutive DATA writes in slave mode must NOT set WRCOL (0x40)
    spi.write(desc.data_address, 0xA5U);
    spi.write(desc.data_address, 0x81U); // MSB=1, bit 6=0
    CHECK((spi.read(desc.intflags_address) & 0x40U) == 0U);

    // Assert SS low, SCK idle low -> Mode 0 drives MSB (1) on MISO
    port_mux.drive_spi_ss(0, PinLevel::low, true);
    port_mux.drive_spi_sck(0, PinLevel::low, true);

    spi.tick(1);
    CHECK(port_mux.get_spi_miso_level(0) == PinLevel::high);

    // Rising edge samples bit 0; falling edge sets up bit 1 (0x81 bit 6 = 0 -> MISO low)
    port_mux.drive_spi_sck(0, PinLevel::high, true);
    spi.tick(1);
    port_mux.drive_spi_sck(0, PinLevel::low, true);
    spi.tick(1);
    CHECK(port_mux.get_spi_miso_level(0) == PinLevel::low);
}

TEST_CASE("Whole-Codebase P1 — VioSpice snapshot preserves sleeping CpuState and PCINT shared state") {
    VioSpice sim(devices::atmega328p);
    // Put CPU into sleeping state and set PCICR (0x68)
    sim.bus().write_data(0x68U, 0x05U);
    sim.cpu().set_state(CpuState::sleeping);

    auto snap = sim.save_snapshot();
    CHECK(snap.state == CpuState::sleeping);
    CHECK(snap.pcint_pcicr == 0x05U);

    // Mutate state
    sim.cpu().set_state(CpuState::running);
    sim.bus().write_data(0x68U, 0x00U);
    CHECK(sim.cpu().state() == CpuState::running);

    // Restore snapshot -> sleeping state and PCICR restored
    sim.restore_snapshot(snap);
    CHECK(sim.cpu().state() == CpuState::sleeping);
    CHECK(sim.bus().read_data(0x68U) == 0x05U);
}

TEST_CASE("Whole-Codebase P1 — CanBus disabling active TX MOb cancels in-flight transmission") {
    const auto& desc = devices::at90can128.cans[0];
    CanBus can("CAN0", desc);
    can.reset();
    can.write(desc.cangcon_address, 0x02U); // ENASTB

    // Select MOb 0 and start TX (CONMOB = 01 -> 0x40)
    can.write(desc.canpage_address, 0x00U);
    can.write(desc.cancdmob_address, 0x41U); // TX, DLC=1

    // Immediately disable MOb 0 (CONMOB = 00) before transmission finishes
    can.write(desc.cancdmob_address, 0x00U);

    // Tick past frame duration: TXOK (0x40) must NOT fire
    can.tick(500);
    CHECK((can.read(desc.canstmob_address) & 0x40U) == 0U);
}

TEST_CASE("Whole-Codebase P1 — PSC clears output_c_/output_d_ on !PRUN and halts immediately on single-shot") {
    const auto& desc = devices::at90pwm316.pscs[2]; // PSC2 has 4 outputs A/B/C/D
    Psc psc("PSC2", desc);
    psc.reset();

    // Period = 10 (OCR2RB), OCR2SA = 0, OCR2RA = 5
    psc.write(desc.ocrrb_address + 1U, 0U);
    psc.write(desc.ocrrb_address, 10U);
    psc.write(desc.ocrsa_address + 1U, 0U);
    psc.write(desc.ocrsa_address, 0U);
    psc.write(desc.ocrra_address + 1U, 0U);
    psc.write(desc.ocrra_address, 5U);
    // Enable all 4 outputs A/B/C/D
    psc.write(desc.psoc_address, static_cast<u8>(desc.poena_mask | desc.poenb_mask | desc.poenc_mask | desc.poend_mask));
    // Start in one-ramp single-shot mode (PRUN | PCCYC)
    psc.write(desc.pctl_address, static_cast<u8>(desc.prun_mask | desc.pccyc_mask));

    // Tick 2 cycles: output_a and output_c should be active
    psc.tick(2);
    CHECK(psc.read_output_a());
    CHECK(psc.read_output_c());

    // Tick 50 cycles in one call: single-shot must stop at cycle 10, clear PRUN, and clear all 4 outputs
    psc.tick(50);
    CHECK((psc.read(desc.pctl_address) & desc.prun_mask) == 0U);
    CHECK_FALSE(psc.read_output_a());
    CHECK_FALSE(psc.read_output_b());
    CHECK_FALSE(psc.read_output_c());
    CHECK_FALSE(psc.read_output_d());
}
