#include "doctest.h"

#include "vioavr/core/adc10b.hpp"
#include "vioavr/core/adc8x.hpp"
#include "vioavr/core/adcea.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include "vioavr/core/can.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/twi8x.hpp"
#include "vioavr/core/uart8x.hpp"
#include "vioavr/core/xmegadc.hpp"

#include <cmath>
#include <limits>

using namespace vioavr::core;

TEST_CASE("Wave F P1: Uart8x TXCIF is W1C only and not auto-cleared by consume_interrupt_request") {
    Uart8xDescriptor d{};
    d.ctrla_address = 0x0805;
    d.ctrlb_address = 0x0806;
    d.ctrlc_address = 0x0807;
    d.status_address = 0x0804;
    d.baud_address = 0x0808;
    d.rxdata_address = 0x0800;
    d.txdata_address = 0x0802;
    d.tx_vector_index = 29;
    d.dre_vector_index = 28;
    d.rx_vector_index = 27;

    PinMux pm(8);
    Uart8x uart(d, pm);
    uart.reset();

    uart.write(d.baud_address, 64);
    uart.write(d.baud_address + 1, 0);
    uart.write(d.ctrlb_address, 0x40); // TXEN
    uart.write(d.ctrla_address, 0x40); // TXCIE
    uart.write(d.txdata_address, 0x55);
    uart.tick(500);

    REQUIRE((uart.read(d.status_address) & 0x40U) != 0U); // TXCIF set

    InterruptRequest req{};
    REQUIRE(uart.consume_interrupt_request(req));
    CHECK(req.vector_index == d.tx_vector_index);
    // TXCIF must remain set after vector dispatch until firmware writes 1 to STATUS.TXCIF
    CHECK((uart.read(d.status_address) & 0x40U) != 0U);

    // W1C clears TXCIF
    uart.write(d.status_address, 0x40U);
    CHECK((uart.read(d.status_address) & 0x40U) == 0U);
}

TEST_CASE("Wave F P1: GpioPort respects PinMux pullup_enabled on floating inputs") {
    auto machine = Machine::create_for_device("ATmega328P");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    auto* portb = machine->get_port("PORTB");
    REQUIRE(portb != nullptr);
    const auto& d = bus.device();

    // Floating input (no external drive) with pull-up enabled on PB1
    bus.write_data(d.ports[0].ddr_address, 0x00U);
    bus.write_data(d.ports[0].port_address, 0x02U);
    CHECK((bus.read_data(d.ports[0].pin_address) & 0x02U) != 0U);

    // PUD suppresses pull-up -> floating input reads LOW
    bus.write_data(d.mcucr_address, 0x10U);
    CHECK((bus.read_data(d.ports[0].pin_address) & 0x02U) == 0U);

    // Clearing PUD restores pull-up -> floating input reads HIGH
    bus.write_data(d.mcucr_address, 0x00U);
    CHECK((bus.read_data(d.ports[0].pin_address) & 0x02U) != 0U);

    // Explicit external LOW drive overrides pull-up
    portb->set_input_levels(0x00U);
    CHECK((bus.read_data(d.ports[0].pin_address) & 0x02U) == 0U);
}

TEST_CASE("Wave F P1: CanBus sets CANGIT.BOFFIT on transition into Bus-Off") {
    CanDescriptor d{};
    d.cangcon_address = 0xD8;
    d.cangsta_address = 0xD9;
    d.cangit_address = 0xDA;
    d.cangie_address = 0xDB;
    d.canen2_address = 0xDC;
    d.canen1_address = 0xDD;
    d.canie2_address = 0xDE;
    d.canie1_address = 0xDF;
    d.cansit2_address = 0xE0;
    d.cansit1_address = 0xE1;
    d.canbt1_address = 0xE2;
    d.canbt2_address = 0xE3;
    d.canbt3_address = 0xE4;
    d.cantcon_address = 0xE5;
    d.cantim_address = 0xE6;
    d.canttc_address = 0xE8;
    d.cantec_address = 0xEA;
    d.canrec_address = 0xEB;
    d.canhpmob_address = 0xEC;
    d.canpage_address = 0xED;
    d.canstmob_address = 0xEE;
    d.cancdmob_address = 0xEF;
    d.canidt_address = 0xF0;
    d.canidm_address = 0xF4;
    d.canstm_address = 0xF8;
    d.canmsg_address = 0xFA;
    d.mob_count = 15;
    d.canit_vector_index = 18;

    CanBus can("CAN0", d);
    can.reset();
    can.write(d.cangcon_address, 0x02U); // ENA
    can.write(d.cangie_address, 0xC0U);  // ENIT | ENBOFF

    for (int i = 0; i < 32; ++i) {
        can.simulate_bus_error();
    }
    REQUIRE(can.read(d.cantec_address) == 255U);
    CHECK((can.read(d.cangsta_address) & 0x02U) != 0U); // BOFF
    CHECK((can.read(d.cangit_address) & 0x40U) != 0U);  // BOFFIT set on transition

    InterruptRequest req{};
    CHECK(can.pending_interrupt_request(req));
    CHECK(req.vector_index == d.canit_vector_index);

    // W1C clears BOFFIT; another bus error while already BOFF must not re-set it
    can.write(d.cangit_address, 0x40U);
    CHECK((can.read(d.cangit_address) & 0x40U) == 0U);
    can.simulate_bus_error();
    CHECK((can.read(d.cangit_address) & 0x40U) == 0U);
}

TEST_CASE("Wave F P1: Twi8x slave-TX releases SDA on ACK bit and samples master NACK into RXACK") {
    Twi8xDescriptor d{};
    d.index = 0;
    d.mctrla_address = 0x08A3;
    d.mctrlb_address = 0x08A4;
    d.mstatus_address = 0x08A5;
    d.mbaud_address = 0x08A6;
    d.maddr_address = 0x08A7;
    d.mdata_address = 0x08A8;
    d.sctrla_address = 0x08A9;
    d.sctrlb_address = 0x08AA;
    d.sstatus_address = 0x08AB;
    d.saddr_address = 0x08AC;
    d.sdata_address = 0x08AD;
    d.saddrmask_address = 0x08AE;

    PinMux pm(8);
    PortMuxDescriptor pmd{};
    pmd.twi[0].sda.pin_addr[0] = 0x0400;
    pmd.twi[0].sda.pin_bit[0] = 0;
    pmd.twi[0].scl.pin_addr[0] = 0x0400;
    pmd.twi[0].scl.pin_bit[0] = 1;
    PortMux port_mux(pmd);
    port_mux.register_port(0x0400, 0);
    port_mux.set_pin_mux(&pm);
    Twi8x twi(d);
    twi.set_port_mux(&port_mux);
    twi.reset();

    // Enable slave at 0x42
    twi.write(d.saddr_address, 0x42U << 1);
    twi.write(d.sctrla_address, 0x01U); // ENABLE
    twi.write(d.sdata_address, 0xA5U);

    // Start + address read (0x42 << 1 | 1)
    twi.inject_bus_address(static_cast<u8>((0x42U << 1) | 1U));
    // Transition slave into tx_data via SCTRLB RESPONSE
    twi.write(d.sctrlb_address, 0x03U);
    // Clock out the address ACK pulse (ack_setup -> ack_pulse -> tx_data)
    port_mux.drive_twi_scl(0, PinLevel::high);
    twi.tick(1);
    port_mux.drive_twi_scl(0, PinLevel::low);
    twi.tick(1);
    port_mux.drive_twi_scl(0, PinLevel::high);
    twi.tick(1);
    // Simulate SCL falling -> rising x8 to clock out 8 data bits (master holds SCL low then high)
    for (int bit = 0; bit < 8; ++bit) {
        port_mux.drive_twi_scl(0, PinLevel::low);
        twi.tick(1);
        port_mux.drive_twi_scl(0, PinLevel::high);
        twi.tick(1);
    }
    // After 8th bit falling edge, slave enters ack_setup and must release SDA for master NACK (high)
    port_mux.drive_twi_scl(0, PinLevel::low);
    twi.tick(1);
    // Verify slave is NOT driving SDA low during NACK bit
    CHECK(port_mux.get_twi_sda_level(0) == PinLevel::high);

    // 9th SCL rising edge samples master NACK (SDA high) into SSTATUS.RXACK (0x10)
    port_mux.drive_twi_scl(0, PinLevel::high);
    twi.tick(1);
    CHECK((twi.read(d.sstatus_address) & 0x10U) != 0U);
}

TEST_CASE("Wave F P1: Adc10b, AdcEa, and XmegaAdc sanitize NaN/Inf voltages") {
    AnalogSignalBank bank;
    bank.set_voltage(0, std::numeric_limits<double>::quiet_NaN());
    bank.set_voltage(1, std::numeric_limits<double>::infinity());

    SUBCASE("Adc10b") {
        Adc10bDescriptor d{};
        d.ctrla_address = 0x0600;
        d.ctrlb_address = 0x0601;
        d.ctrlc_address = 0x0602;
        d.ctrld_address = 0x0603;
        d.ctrle_address = 0x0604;
        d.ctrlf_address = 0x0605;
        d.intctrl_address = 0x0606;
        d.intflags_address = 0x0607;
        d.status_address = 0x0608;
        d.command_address = 0x060A;
        d.muxpos_address = 0x060B;
        d.result_address = 0x0610;
        Adc10b adc(d);
        adc.reset();
        adc.set_analog_signal_bank(&bank);
        adc.write(d.ctrla_address, 0x01U);
        adc.write(d.muxpos_address, 0x00U); // NaN
        adc.write(d.command_address, 0x01U); // START
        adc.tick(10000);
        CHECK(adc.read(d.result_address) == 0U);
        CHECK(adc.read(d.result_address + 1) == 0U);
    }

    SUBCASE("AdcEa") {
        AdcEaDescriptor d{};
        d.ctrla_address = 0x0600;
        d.ctrlb_address = 0x0601;
        d.ctrlc_address = 0x0602;
        d.ctrld_address = 0x0603;
        d.intctrl_address = 0x0604;
        d.intflags_address = 0x0605;
        d.status_address = 0x0606;
        d.ctrle_address = 0x0608;
        d.ctrlf_address = 0x0609;
        d.command_address = 0x060A;
        d.muxpos_address = 0x060C;
        d.muxneg_address = 0x060D;
        d.result_address = 0x0610;
        AdcEa adc(d);
        adc.reset();
        adc.set_analog_signal_bank(&bank);
        adc.write(d.ctrla_address, 0x01U);
        // Single-ended NaN
        adc.write(d.muxpos_address, 0x00U);
        adc.write(d.command_address, 0x21U); // 12-bit, START
        adc.tick(10000);
        CHECK(adc.read(d.result_address) == 0U);
        CHECK(adc.read(d.result_address + 1) == 0U);
        // Differential NaN
        adc.write(d.muxpos_address, 0x00U);
        adc.write(d.muxneg_address, 0x01U);
        adc.write(d.command_address, 0xA1U); // DIFF, 12-bit, START
        adc.tick(10000);
        CHECK(adc.read(d.result_address) == 0U);
        CHECK(adc.read(d.result_address + 1) == 0U);
    }

    SUBCASE("XmegaAdc") {
        XmegaAdcDescriptor d{};
        d.ctrla_address = 0x0200;
        d.ctrlb_address = 0x0201;
        d.refctrl_address = 0x0202;
        d.evctrl_address = 0x0203;
        d.prescaler_address = 0x0204;
        d.intflags_address = 0x0206;
        d.muxctrl_address = 0x0221;
        d.ch0res_address = 0x0224;
        d.ch_intctrl_address = 0x0222;
        XmegaAdc adc(d);
        adc.reset();
        adc.set_analog_signal_bank(&bank);
        adc.write(d.ctrla_address, 0x01U); // ENABLE
        adc.write(d.muxctrl_address, 0x00U); // CH0 = NaN
        adc.write(d.ctrla_address, 0x05U); // ENABLE | CH0START
        adc.tick(10000);
        CHECK(adc.read(d.ch0res_address) == 0U);
        CHECK(adc.read(d.ch0res_address + 1) == 0U);
    }
}

TEST_CASE("Wave F P1: Adc8x RESL read clears interrupt_pending immediately") {
    Adc8xDescriptor d{};
    d.ctrla_address = 0x0600;
    d.ctrlb_address = 0x0601;
    d.ctrlc_address = 0x0602;
    d.ctrld_address = 0x0603;
    d.ctrle_address = 0x0604;
    d.sampctrl_address = 0x0605;
    d.muxpos_address = 0x0606;
    d.command_address = 0x0608;
    d.intctrl_address = 0x060A;
    d.intflags_address = 0x060B;
    d.res_address = 0x0610;
    d.res_ready_vector_index = 22;

    AnalogSignalBank bank;
    bank.set_voltage(0, 2.5);

    Adc8x adc(d);
    adc.reset();
    adc.set_analog_signal_bank(&bank);
    adc.write(d.intctrl_address, 0x01U); // RESRDY IE
    adc.write(d.ctrla_address, 0x01U);   // ENABLE
    adc.write(d.command_address, 0x01U); // STCONV
    adc.tick(500);

    REQUIRE(adc.interrupt_pending());
    (void)adc.read(d.res_address); // RESL clears RESRDY
    CHECK_FALSE(adc.interrupt_pending());
}
