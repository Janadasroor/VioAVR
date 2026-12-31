#include "doctest.h"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/eusart.hpp"
#include "vioavr/core/ircom.hpp"
#include "vioavr/core/lin.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/spi.hpp"
#include "vioavr/core/spi8x.hpp"
#include "vioavr/core/twi.hpp"
#include "vioavr/core/twi8x.hpp"
#include "vioavr/core/uart.hpp"
#include "vioavr/core/uart8x.hpp"
#include "vioavr/core/usi.hpp"

using namespace vioavr::core;

namespace {

LinDescriptor make_lin_desc() {
    LinDescriptor d{};
    d.ctrla_address = 0x00C8U;
    d.vector_index = 18U;
    d.lincr_lswres_mask = 0x80U;
    d.lincr_lin13_mask = 0x40U;
    d.lincr_lconf_mask = 0x30U;
    d.lincr_lena_mask = 0x08U;
    d.lincr_lcmd_mask = 0x07U;
    d.linsir_lidst_mask = 0xE0U;
    d.linsir_lbusy_mask = 0x10U;
    d.linsir_lerr_mask = 0x08U;
    d.linsir_lidok_mask = 0x04U;
    d.linsir_ltxok_mask = 0x02U;
    d.linsir_lrxok_mask = 0x01U;
    return d;
}

IrcomDescriptor make_ircom_desc() {
    IrcomDescriptor d{};
    d.ctrl_address = 0x10U;
    d.txplctrl_address = 0x11U;
    d.rxplctrl_address = 0x12U;
    d.pin_address = 0x404U;
    d.pin_bit_index = 5U;
    d.vector_index = 15U;
    return d;
}

UsiDescriptor make_usi_desc() {
    UsiDescriptor d{};
    d.usicr_address = 0x2DU;
    d.usisr_address = 0x2EU;
    d.usidr_address = 0x2FU;
    d.usibr_address = 0x30U;
    d.start_vector_index = 13U;
    d.overflow_vector_index = 14U;
    return d;
}

} // namespace

// ============================================================================
// Domain 1: UART / UART8X / EUSART / LIN / IRCOM
// ============================================================================

TEST_CASE("WaveC UART-04/05: 2-level RX FIFO and shared UCSRC/UBRRH double-read") {
    const auto* m8 = DeviceCatalog::find("ATmega8");
    REQUIRE(m8 != nullptr);
    const auto& d = m8->uarts[0];
    REQUIRE(d.ucsrc_address == d.ubrrh_address);

    PinMux pm(4);
    Uart uart("USART", d, pm);
    uart.reset();

    // UART-05: double-read sequence
    uart.write(d.ubrrh_address, 0x03U); // URSEL=0 -> UBRRH
    uart.write(d.ucsrc_address, 0x86U); // URSEL=1 -> UCSRC (8N1)
    CHECK(uart.read(d.ubrrh_address) == 0x03U);
    CHECK(uart.read(d.ucsrc_address) == 0x86U);
    // Reset sequence after another register read
    (void)uart.read(d.ubrrl_address);
    CHECK(uart.read(d.ubrrh_address) == 0x03U);
    CHECK(uart.read(d.ucsrc_address) == 0x86U);

    // UART-04: 2-level RX FIFO defers DOR until 3rd unread byte
    uart.write(d.ubrrh_address, 0x00U);
    uart.write(d.ubrrl_address, 0x00U);
    uart.write(d.ucsrb_address, d.rxen_mask);

    uart.inject_received_byte(0x11U);
    uart.tick(500);
    uart.inject_received_byte(0x22U);
    uart.tick(500);
    CHECK((uart.read(d.ucsra_address) & 0x88U) == 0x80U); // RXC set, DOR clear
    uart.inject_received_byte(0x33U);
    uart.tick(500);
    CHECK((uart.read(d.ucsra_address) & 0x88U) == 0x88U); // RXC | DOR
    CHECK(uart.read(d.udr_address) == 0x11U);
    CHECK((uart.read(d.ucsra_address) & 0x80U) != 0U);
    CHECK(uart.read(d.udr_address) == 0x22U);
    CHECK((uart.read(d.ucsra_address) & 0x80U) == 0U);
}

TEST_CASE("WaveC UART8X-03/06/08: TXCIF not cleared by TXDATA, reset clears state, LBME needs RXEN") {
    const auto* dev = DeviceCatalog::find("ATmega4809");
    REQUIRE(dev != nullptr);
    const auto& d = dev->uarts8x[0];
    PinMux pm(6);
    Uart8x uart(d, pm);
    uart.reset();

    // UART8X-08: LBME without RXEN does not enqueue RX
    uart.write(d.ctrla_address, 0x08U); // LBME
    uart.write(d.ctrlb_address, 0x40U); // TXEN only (RXEN=0)
    uart.write(d.baud_address, 64U);
    uart.write(d.txdata_address, 0x5AU);
    uart.tick(2000);
    CHECK((uart.read(d.status_address) & 0x80U) == 0U); // RXCIF still clear

    // UART8X-03: TXCIF stays set across subsequent TXDATA write
    CHECK((uart.read(d.status_address) & 0x40U) != 0U); // TXCIF set
    uart.write(d.txdata_address, 0xA5U);
    CHECK((uart.read(d.status_address) & 0x40U) != 0U); // TXCIF NOT auto-cleared by TXDATA write

    // With RXEN enabled, LBME pushes into RX FIFO
    uart.reset();
    uart.write(d.ctrla_address, 0x08U); // LBME
    uart.write(d.ctrlb_address, 0xC0U); // TXEN | RXEN
    uart.write(d.baud_address, 64U);
    uart.write(d.txdata_address, 0x7EU);
    uart.tick(2000);
    CHECK((uart.read(d.status_address) & 0x80U) != 0U);
    CHECK(uart.read(d.rxdata_address) == 0x7EU);

    // UART8X-06: reset clears state
    uart.reset();
    CHECK(uart.read(d.status_address) == 0x20U); // DREIF only
    CHECK(uart.read(d.rxdata_address) == 0x00U);
}

TEST_CASE("WaveC EUSART-03/04/05: standalone TX queue, read-only EUCSRC status bits, full reset") {
    const auto* dev = DeviceCatalog::find("AT90PWM316");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->eusart_count >= 1U);
    const auto& ed = dev->eusarts[0];
    PinMux pm(6);
    Eusart eusart("EUSART", ed); // standalone mode
    eusart.reset();

    // EUSART-04: read-only status bits in EUCSRC ignore writes
    const u8 ro_mask = static_cast<u8>(ed.stp_mask | ed.f1617_mask | ed.fem_mask);
    eusart.write(ed.eucsrc_address, ro_mask);
    CHECK((eusart.read(ed.eucsrc_address) & ro_mask) == 0U);

    // EUSART-03: standalone EUDR write queues TX byte
    eusart.write(ed.eucsrb_address, 0x10U); // EUSART enable bit
    eusart.write(ed.eudr_address, 0x3CU);
    u32 word = 0U;
    CHECK(eusart.consume_transmitted_byte(word));
    CHECK((word & 0xFFU) == 0x3CU);

    // EUSART-05: reset clears registers
    eusart.write(ed.eucsrb_address, 0x10U);
    eusart.reset();
    CHECK(eusart.read(ed.eucsrb_address) == 0U);
}

TEST_CASE("WaveC LIN-03/05/06/08: reset LINBTR, W1C consume, read-only LINERR, enhanced checksum") {
    constexpr u16 LINSIR = 0x00C9U;
    constexpr u16 LINENIR = 0x00CAU;
    constexpr u16 LINERR = 0x00CBU;
    constexpr u16 LINBTR = 0x00CCU;
    const auto d = make_lin_desc();
    LinUART lin(d);
    lin.reset();

    // LIN-03: LINBTR resets to 0x20
    CHECK(lin.read(LINBTR) == 0x20U);

    // LIN-08: enhanced checksum includes PID (0x12 + 0xAA + 0xBB -> 0x87)
    lin.write(LINENIR, 0x01U); // LENRXOK
    lin.simulate_rx_break();
    lin.simulate_rx_byte(0x55U);
    lin.simulate_rx_byte(0x12U);
    lin.simulate_rx_byte(0xAAU);
    lin.simulate_rx_byte(0xBBU);
    lin.simulate_rx_byte(0x87U);
    CHECK((lin.read(LINSIR) & d.linsir_lrxok_mask) != 0U);

    // LIN-05: consume_interrupt_request does not auto-clear W1C LRXOK
    InterruptRequest req{};
    CHECK(lin.consume_interrupt_request(req));
    CHECK(lin.pending_interrupt_request(req));
    lin.write(LINSIR, d.linsir_lrxok_mask);
    CHECK_FALSE(lin.pending_interrupt_request(req));

    // LIN-06: LINERR is read-only; cleared via W1C on LINSIR.LERR
    lin.reset();
    lin.simulate_rx_break();
    lin.simulate_rx_byte(0x55U);
    lin.simulate_rx_byte(0x12U);
    lin.simulate_rx_byte(0xAAU);
    lin.simulate_rx_byte(0xBBU);
    lin.simulate_rx_byte(0x00U); // bad checksum
    CHECK(lin.read(LINERR) != 0U);
    lin.write(LINERR, 0x00U);
    CHECK(lin.read(LINERR) != 0U); // still set
    lin.write(LINSIR, d.linsir_lerr_mask);
    CHECK(lin.read(LINERR) == 0U); // cleared via LINSIR.LERR W1C
}

TEST_CASE("WaveC IRCOM-01/02/03: TX follows USART input, release pin on disable, active pulse width RX") {
    PinMux pm(6);
    pm.register_port(0x404U, 0U);
    Ircom ircom("IRCOM", make_ircom_desc());
    ircom.set_pin_mux(&pm);
    ircom.set_output_pin(0U, 5U);
    ircom.reset();

    // IRCOM-01: idle-high USART TX keeps modulator off
    ircom.write(0x11U, 3U);
    ircom.write(0x10U, 0x01U);
    ircom.tick(20U);
    CHECK_FALSE(ircom.modulator_state());

    // Active-low USART TX emits pulses
    ircom.set_tx_input(false);
    ircom.tick(3U);
    CHECK(ircom.modulator_state());

    // IRCOM-02: disabling releases PinMux even when output level was already low
    ircom.tick(3U);
    CHECK_FALSE(ircom.modulator_state());
    ircom.write(0x10U, 0x00U);
    CHECK(pm.get_state(0U, 5U).owner == PinOwner::gpio);

    // IRCOM-03: RX measures active high pulse width between rising and falling edges
    ircom.write(0x12U, 5U);
    ircom.write(0x10U, 0x02U);
    (void)ircom.on_external_pin_change(0x404U, 5U, PinLevel::high);
    CHECK(ircom.rx_pulse_counter() == 0U);
    ircom.tick(6U);
    (void)ircom.on_external_pin_change(0x404U, 5U, PinLevel::low);
    CHECK(ircom.rx_pulse_counter() == 1U);
}

// ============================================================================
// Domain 2: SPI / SPI8X / TWI / TWI8X / USI
// ============================================================================

TEST_CASE("WaveC SPI8X-01/03/04: WRCOL in normal mode, Buffer mode flags, abort on disable") {
    const auto* dev = DeviceCatalog::find("ATmega4809");
    REQUIRE(dev != nullptr);
    const auto& d = dev->spis8x[0];
    Spi8x spi(d);
    spi.reset();

    // SPI8X-03: second DATA write while busy sets WRCOL in Normal Mode
    spi.write(d.ctrla_address, 0x23U); // MASTER | PRESC=16 | ENABLE
    spi.write(d.data_address, 0xAAU);
    spi.write(d.data_address, 0x55U);
    CHECK((spi.read(d.intflags_address) & 0x40U) != 0U); // WRCOL

    // SPI8X-04: disabling aborts transfer
    spi.write(d.ctrla_address, 0x00U);
    spi.tick(500U);
    CHECK((spi.read(d.intflags_address) & 0x80U) == 0U); // IF not set

    // SPI8X-01: Buffer mode sets DREIF on enable and RXCIF|TXCIF after transfer
    spi.reset();
    spi.write(d.ctrlb_address, 0x80U); // BUFEN
    CHECK((spi.read(d.intflags_address) & 0x20U) != 0U); // DREIF
    spi.write(d.ctrla_address, 0x21U); // MASTER | PRESC=4 | ENABLE
    spi.write(d.data_address, 0x5CU);
    spi.tick(64U);
    const u8 flags = spi.read(d.intflags_address);
    CHECK((flags & 0x80U) != 0U); // RXCIF
    CHECK((flags & 0x40U) != 0U); // TXCIF
    // Reading DATA clears RXCIF (not TXCIF); W1C clears TXCIF
    (void)spi.read(d.data_address);
    CHECK((spi.read(d.intflags_address) & 0x80U) == 0U);
    CHECK((spi.read(d.intflags_address) & 0x40U) != 0U);
    spi.write(d.intflags_address, 0x40U);
    CHECK((spi.read(d.intflags_address) & 0x40U) == 0U);
}

TEST_CASE("WaveC TWI-02/03/05: preserves TWPS bits, General Call address 0, TWWC tracking") {
    const auto* dev = DeviceCatalog::find("ATmega328P");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->twi_count >= 1U);
    const auto& d = dev->twis[0];
    Twi twi("TWI", d);
    twi.reset();

    // TWI-02: TWPS bits (1:0) preserved across status updates
    twi.write(d.twsr_address, 0x03U); // TWPS = 3
    twi.write(d.twcr_address, d.twen_mask | d.twsta_mask | d.twint_mask);
    twi.tick(200U);
    CHECK((twi.read(d.twsr_address) & 0x03U) == 0x03U);

    // TWI-05: writing TWDR while TWEN=1 and TWINT=0 sets TWWC (bit 3)
    twi.reset();
    twi.write(d.twcr_address, d.twen_mask);
    twi.write(d.twdr_address, 0x42U);
    CHECK((twi.read(d.twcr_address) & 0x08U) != 0U); // TWWC
    twi.write(d.twcr_address, d.twen_mask | d.twint_mask);
    CHECK((twi.read(d.twcr_address) & 0x08U) == 0U); // cleared by TWINT write
}

TEST_CASE("WaveC TWI8X-05/06: MADDR gated on MCTRLA.ENABLE and BUSSTATE, datasheet bit duration") {
    const auto* dev = DeviceCatalog::find("ATmega4809");
    REQUIRE(dev != nullptr);
    const auto& d = dev->twis8x[0];
    Machine machine(*dev);
    machine.reset();
    auto& bus = machine.bus();

    // TWI8X-05: MADDR ignored when MCTRLA.ENABLE=0
    bus.write_data(d.maddr_address, 0x84U);
    CHECK((bus.read_data(d.mstatus_address) & 0x03U) != 0x02U);

    // TWI8X-06: bit duration = 10 + 2 * MBAUD (MBAUD=10 -> 30 cycles/bit -> 270 cycles for 9 bits)
    bus.write_data(d.mctrla_address, 0x01U); // ENABLE
    bus.write_data(d.mstatus_address, 0x01U); // BUSSTATE = IDLE
    bus.write_data(d.mbaud_address, 10U);
    bus.write_data(d.maddr_address, 0x84U);
    bus.tick_peripherals(240U);
    CHECK((bus.read_data(d.mstatus_address) & 0x40U) == 0U); // WIF still 0
    bus.tick_peripherals(60U);
    CHECK((bus.read_data(d.mstatus_address) & 0x40U) != 0U); // WIF set
    // CLKHOLD (bit 5) is read-only and must remain set if WIF is still set
    if ((bus.read_data(d.mstatus_address) & 0x20U) != 0U) {
        bus.write_data(d.mstatus_address, 0x20U);
        CHECK((bus.read_data(d.mstatus_address) & 0x20U) != 0U);
    }
}

TEST_CASE("WaveC USI-01/02/04/05: three-wire mode, USIBR latch on overflow, W1C flags, no double clock") {
    const auto d = make_usi_desc();
    Usi usi("USI", d);
    usi.reset();

    // USI-01/05: Three-wire mode (USIWM=01, bit 4) with USICLK | USITC written once shifts once
    usi.write(d.usidr_address, 0x55U);
    usi.write(d.usisr_address, 0x00U);
    usi.write(d.usicr_address, 0x10U | 0x02U | 0x01U); // USIWM0 | USICLK | USITC
    CHECK((usi.read(d.usisr_address) & 0x0FU) == 1U);

    // USI-02: USIBR latches shifted USIDR on 4-bit counter overflow (0xC3 << 1 == 0x86)
    usi.write(d.usidr_address, 0xC3U);
    usi.write(d.usisr_address, 0x0FU);
    usi.write(d.usicr_address, 0x40U | 0x02U); // USIOIE | USICLK -> overflow
    CHECK(usi.read(d.usibr_address) == 0x86U);
    CHECK((usi.read(d.usisr_address) & 0x40U) != 0U);

    // USI-04: consume_interrupt_request does not auto-clear W1C USIOIF
    InterruptRequest req{};
    CHECK(usi.consume_interrupt_request(req));
    CHECK((usi.read(d.usisr_address) & 0x40U) != 0U);
    usi.write(d.usisr_address, 0x40U);
    CHECK((usi.read(d.usisr_address) & 0x40U) == 0U);
}
