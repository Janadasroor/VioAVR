#include "doctest.h"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/ext_interrupt.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/pin_change_interrupt.hpp"
#include "vioavr/core/pin_mux.hpp"

using namespace vioavr::core;

TEST_CASE("Audit P1 [W3-EXT01]: ATmega32 INT0/INT1 use MCUCR(0x55), GICR(0x5B, bits 6/7), GIFR(0x5A)") {
    const auto* dev = DeviceCatalog::find("ATmega32");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->ext_interrupt_count > 0);
    const auto& d = dev->ext_interrupts[0];
    CHECK(d.eicra_address == 0x55U);
    CHECK(d.eimsk_address == 0x5BU);
    CHECK(d.eifr_address == 0x5AU);
    CHECK(d.int_masks[0] == 0x40U);
    CHECK(d.int_masks[1] == 0x80U);
    CHECK(d.int_masks[2] == 0x20U);

    MemoryBus bus{*dev};
    PinMux mux{8};
    ExtInterrupt ext{"EXTINT", d, mux, 1U};
    ext.set_memory_bus(&bus);
    bus.attach_peripheral(ext);
    ext.reset();

    // Configure INT0 falling edge (ISC01=1, ISC00=0 -> 0x02) and enable INT0 in GICR bit 6 (0x40)
    ext.write(d.eicra_address, 0x02U);
    ext.write(d.eimsk_address, 0x40U);
    ext.set_int0_level(true);
    ext.set_int0_level(false);

    CHECK((ext.read(d.eifr_address) & 0x40U) == 0x40U);
    InterruptRequest req{};
    REQUIRE(ext.consume_interrupt_request(req));
    CHECK(req.vector_index == 1U);
    CHECK((ext.read(d.eifr_address) & 0x40U) == 0x00U);

    // Configure INT1 rising edge (ISC11=1, ISC10=1 -> 0x0C) and enable INT1 in GICR bit 7 (0x80)
    ext.write(d.eicra_address, 0x0CU);
    ext.write(d.eimsk_address, 0x80U);
    ext.set_int1_level(false);
    ext.set_int1_level(true);

    CHECK((ext.read(d.eifr_address) & 0x80U) == 0x80U);
    REQUIRE(ext.consume_interrupt_request(req));
    CHECK(req.vector_index == 2U);
    CHECK((ext.read(d.eifr_address) & 0x80U) == 0x00U);
}

TEST_CASE("Audit P1 [W3-EXT02]: ATtiny85 INT0 uses GIMSK bit 6 (0x40) and GIFR bit 6 (0x40)") {
    const auto* dev = DeviceCatalog::find("ATtiny85");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->ext_interrupt_count > 0);
    const auto& d = dev->ext_interrupts[0];
    CHECK(d.eicra_address == 0x55U);
    CHECK(d.eimsk_address == 0x5BU);
    CHECK(d.eifr_address == 0x5AU);
    CHECK(d.int_masks[0] == 0x40U);

    MemoryBus bus{*dev};
    PinMux mux{4};
    ExtInterrupt ext{"EXTINT", d, mux, 1U};
    ext.set_memory_bus(&bus);
    bus.attach_peripheral(ext);
    ext.reset();

    ext.write(d.eicra_address, 0x02U); // Falling edge on INT0
    ext.write(d.eimsk_address, 0x40U); // GIMSK.INT0 (bit 6)
    ext.set_int0_level(true);
    ext.set_int0_level(false);

    CHECK((ext.read(d.eifr_address) & 0x40U) == 0x40U);
    InterruptRequest req{};
    REQUIRE(ext.consume_interrupt_request(req));
    CHECK(req.vector_index == 1U);
}

TEST_CASE("Audit P1 [W3-EXT03]: ATtiny20 AVR8L INT0 uses MCUCR(0x3A), GIMSK(0x0C, bit 0), GIFR(0x0B)") {
    const auto* dev = DeviceCatalog::find("ATtiny20");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->ext_interrupt_count > 0);
    const auto& d = dev->ext_interrupts[0];
    CHECK(d.eicra_address == 0x3AU);
    CHECK(d.eimsk_address == 0x0CU);
    CHECK(d.eifr_address == 0x0BU);
}

TEST_CASE("Audit P1 [W3-PCINT01]: ATmega169P/ATmega162/ATmega329 PCINTs map EIMSK/GICR enable & flag masks") {
    const auto* m169p = DeviceCatalog::find("ATmega169P");
    REQUIRE(m169p != nullptr);
    REQUIRE(m169p->pcint_count >= 2);
    CHECK(m169p->pcints[0].pcicr_address == 0x3DU);
    CHECK(m169p->pcints[0].pcifr_address == 0x3CU);
    CHECK(m169p->pcints[0].pcicr_enable_mask == 0x40U);
    CHECK(m169p->pcints[0].pcifr_flag_mask == 0x40U);
    CHECK(m169p->pcints[1].pcicr_enable_mask == 0x80U);
    CHECK(m169p->pcints[1].pcifr_flag_mask == 0x80U);

    const auto* m162 = DeviceCatalog::find("ATmega162");
    REQUIRE(m162 != nullptr);
    REQUIRE(m162->pcint_count >= 2);
    CHECK(m162->pcints[0].pcicr_address == 0x5BU);
    CHECK(m162->pcints[0].pcifr_address == 0x5AU);
    CHECK(m162->pcints[0].pcicr_enable_mask == 0x08U);
    CHECK(m162->pcints[1].pcicr_enable_mask == 0x10U);

    const auto* m329 = DeviceCatalog::find("ATmega329");
    REQUIRE(m329 != nullptr);
    REQUIRE(m329->pcint_count >= 2);
    CHECK(m329->pcints[0].pcicr_address == 0x3DU);
    CHECK(m329->pcints[0].pcifr_address == 0x3CU);
    CHECK(m329->pcints[0].pcicr_enable_mask == 0x10U);
    CHECK(m329->pcints[1].pcicr_enable_mask == 0x20U);
}

TEST_CASE("Audit P1 [W4-PCINT01]: ATtiny13/84/2313/88/10/1634 have ATDF-verified PCINT descriptors") {
    const auto* t13 = DeviceCatalog::find("ATtiny13");
    REQUIRE(t13 != nullptr);
    REQUIRE(t13->pcint_count == 1U);
    CHECK(t13->pcints[0].pcicr_address == 0x5BU);
    CHECK(t13->pcints[0].pcifr_address == 0x5AU);
    CHECK(t13->pcints[0].pcmsk_address == 0x35U);
    CHECK(t13->pcints[0].pcicr_enable_mask == 0x20U);
    CHECK(t13->pcints[0].vector_index == 2U);

    const auto* t84 = DeviceCatalog::find("ATtiny84");
    REQUIRE(t84 != nullptr);
    REQUIRE(t84->pcint_count == 2U);
    CHECK(t84->pcints[0].pcicr_address == 0x5BU);
    CHECK(t84->pcints[0].pcmsk_address == 0x32U);
    CHECK(t84->pcints[0].pcicr_enable_mask == 0x10U);
    CHECK(t84->pcints[0].vector_index == 2U);
    CHECK(t84->pcints[1].pcmsk_address == 0x40U);
    CHECK(t84->pcints[1].pcicr_enable_mask == 0x20U);
    CHECK(t84->pcints[1].vector_index == 3U);

    const auto* t88 = DeviceCatalog::find("ATtiny88");
    REQUIRE(t88 != nullptr);
    REQUIRE(t88->pcint_count == 4U);
    CHECK(t88->pcints[0].pcicr_address == 0x68U);
    CHECK(t88->pcints[0].pcifr_address == 0x3BU);
    CHECK(t88->pcints[3].pcmsk_address == 0x6AU);
    CHECK(t88->pcints[3].vector_index == 6U);

    const auto* t10 = DeviceCatalog::find("ATtiny10");
    REQUIRE(t10 != nullptr);
    REQUIRE(t10->pcint_count == 1U);
    CHECK(t10->pcints[0].pcicr_address == 0x12U);
    CHECK(t10->pcints[0].pcifr_address == 0x11U);
    CHECK(t10->pcints[0].pcmsk_address == 0x10U);
    CHECK(t10->pcints[0].vector_index == 2U);

    const auto* t1634 = DeviceCatalog::find("ATtiny1634");
    REQUIRE(t1634 != nullptr);
    REQUIRE(t1634->pcint_count == 3U);
    CHECK(t1634->pcints[0].pcicr_address == 0x5CU);
    CHECK(t1634->pcints[0].pcifr_address == 0x5BU);
    CHECK(t1634->pcints[2].pcmsk_address == 0x49U);
    CHECK(t1634->pcints[2].vector_index == 4U);
}

TEST_CASE("Audit P1 [W4-PCINT02]: ATtiny84 PCINT0 fires via GIMSK(0x5B, bit 4) and PCMSK0(0x32)") {
    const auto* dev = DeviceCatalog::find("ATtiny84");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->pcint_count >= 1U);
    REQUIRE(dev->port_count >= 1U);
    const auto& d = dev->pcints[0];

    MemoryBus bus{*dev};
    PinMux mux{8};
    GpioPort porta{dev->ports[0], mux};
    PinChangeInterrupt pcint{"PCINT0", d, porta};
    pcint.set_memory_bus(&bus);
    bus.attach_peripheral(porta);
    bus.attach_peripheral(pcint);
    porta.reset();
    pcint.reset();

    pcint.write(d.pcmsk_address, 0x01U); // Enable PCINT0 (PA0)
    pcint.write(d.pcicr_address, 0x10U); // GIMSK.PCIE0 (bit 4)
    pcint.notify_pin_change(0x01U);

    CHECK((pcint.read(d.pcifr_address) & 0x10U) == 0x10U);
    InterruptRequest req{};
    REQUIRE(pcint.consume_interrupt_request(req));
    CHECK(req.vector_index == 2U);
}

TEST_CASE("Audit P1 [W5-USART01]: Multi-USART ATmega & ATtiny USART descriptors have ATDF-verified vectors and UBRR") {
    const auto* m1280 = DeviceCatalog::find("ATmega1280");
    REQUIRE(m1280 != nullptr);
    REQUIRE(m1280->uart_count == 4U);
    CHECK(m1280->uarts[0].rx_vector_index == 25U);
    CHECK(m1280->uarts[1].rx_vector_index == 36U);
    CHECK(m1280->uarts[1].udre_vector_index == 37U);
    CHECK(m1280->uarts[1].tx_vector_index == 38U);
    CHECK(m1280->uarts[2].rx_vector_index == 51U);
    CHECK(m1280->uarts[3].rx_vector_index == 54U);

    const auto* m328pb = DeviceCatalog::find("ATmega328PB");
    REQUIRE(m328pb != nullptr);
    REQUIRE(m328pb->uart_count == 2U);
    CHECK(m328pb->uarts[1].rx_vector_index == 28U);
    CHECK(m328pb->uarts[1].udre_vector_index == 29U);
    CHECK(m328pb->uarts[1].tx_vector_index == 30U);

    const auto* t2313 = DeviceCatalog::find("ATtiny2313");
    REQUIRE(t2313 != nullptr);
    REQUIRE(t2313->uart_count == 1U);
    CHECK(t2313->uarts[0].udr_address == 0x2CU);
    CHECK(t2313->uarts[0].ubrrl_address == 0x29U);
    CHECK(t2313->uarts[0].ubrrh_address == 0x22U);
    CHECK(t2313->uarts[0].rx_vector_index == 7U);

    const auto* t841 = DeviceCatalog::find("ATtiny841");
    REQUIRE(t841 != nullptr);
    REQUIRE(t841->uart_count == 2U);
    CHECK(t841->uarts[0].udr_address == 0x80U);
    CHECK(t841->uarts[0].ubrrl_address == 0x81U);
    CHECK(t841->uarts[0].rx_vector_index == 22U);
    CHECK(t841->uarts[1].udr_address == 0x90U);
    CHECK(t841->uarts[1].ubrrl_address == 0x91U);
    CHECK(t841->uarts[1].rx_vector_index == 26U);
}

TEST_CASE("Audit P1 [W5-SPI-TWI01]: ATmega328PB/324PB SPI1 & TWI0/1 and ATtiny SPI/TWI have ATDF-verified registers, masks, and vectors") {
    const auto* m328pb = DeviceCatalog::find("ATmega328PB");
    REQUIRE(m328pb != nullptr);
    REQUIRE(m328pb->spi_count == 2U);
    CHECK(m328pb->spis[1].spcr_address == 0xACU);
    CHECK(m328pb->spis[1].spsr_address == 0xADU);
    CHECK(m328pb->spis[1].spdr_address == 0xAEU);
    CHECK(m328pb->spis[1].spe_mask == 0x40U);
    CHECK(m328pb->spis[1].vector_index == 39U);

    REQUIRE(m328pb->twi_count == 2U);
    CHECK(m328pb->twis[0].twbr_address == 0xB8U);
    CHECK(m328pb->twis[0].twcr_address == 0xBCU);
    CHECK(m328pb->twis[0].twen_mask == 0x04U);
    CHECK(m328pb->twis[0].twie_mask == 0x01U);
    CHECK(m328pb->twis[0].vector_index == 24U);
    CHECK(m328pb->twis[1].twbr_address == 0xD8U);
    CHECK(m328pb->twis[1].twcr_address == 0xDCU);
    CHECK(m328pb->twis[1].vector_index == 40U);

    const auto* t88 = DeviceCatalog::find("ATtiny88");
    REQUIRE(t88 != nullptr);
    REQUIRE(t88->spi_count == 1U);
    CHECK(t88->spis[0].vector_index == 15U);
    REQUIRE(t88->twi_count == 1U);
    CHECK(t88->twis[0].vector_index == 19U);
}

TEST_CASE("Audit P1 [W5-ADC01]: ATtiny ADCL/ADCH, ATmega DIDR2, and AVR-DD WCOMP vectors match ATDF") {
    const auto* t13 = DeviceCatalog::find("ATtiny13");
    REQUIRE(t13 != nullptr);
    REQUIRE(t13->adc_count == 1U);
    CHECK(t13->adcs[0].adcl_address == 0x24U);
    CHECK(t13->adcs[0].adch_address == 0x25U);

    const auto* t20 = DeviceCatalog::find("ATtiny20");
    REQUIRE(t20 != nullptr);
    REQUIRE(t20->adc_count == 1U);
    CHECK(t20->adcs[0].adcl_address == 0x0EU);
    CHECK(t20->adcs[0].adch_address == 0x0FU);
    CHECK(t20->adcs[0].vector_index == 13U);

    const auto* m2560 = DeviceCatalog::find("ATmega2560");
    REQUIRE(m2560 != nullptr);
    REQUIRE(m2560->adc_count == 1U);
    CHECK(m2560->adcs[0].didr2_address == 0x7DU);

    const auto* dd32 = DeviceCatalog::find("AVR64DD32");
    REQUIRE(dd32 != nullptr);
    REQUIRE(dd32->adc8x_count == 1U);
    CHECK(dd32->adcs8x[0].wcomp_vector_index == 27U);
}

TEST_CASE("Audit P1 [W6-T8-T16-AC01]: ATmega169P/16U2 & ATtiny84/10/841 Timer8, Timer16, and AC match ATDF") {
    const auto* m169p = DeviceCatalog::find("ATmega169P");
    REQUIRE(m169p != nullptr);
    REQUIRE(m169p->timer8_count >= 2U);
    CHECK(m169p->timers8[0].compare_a_vector_index == 10U);
    CHECK(m169p->timers8[1].compare_a_vector_index == 4U);

    const auto* m16u2 = DeviceCatalog::find("ATmega16U2");
    REQUIRE(m16u2 != nullptr);
    REQUIRE(m16u2->timer16_count >= 1U);
    CHECK(m16u2->timers16[0].compare_a_vector_index == 15U);
    CHECK(m16u2->timers16[0].compare_b_vector_index == 16U);

    const auto* t84 = DeviceCatalog::find("ATtiny84");
    REQUIRE(t84 != nullptr);
    REQUIRE(t84->timer8_count >= 1U);
    CHECK(t84->timers8[0].compare_a_vector_index == 9U);
    CHECK(t84->timers8[0].compare_b_vector_index == 10U);
    CHECK(t84->timers8[0].overflow_vector_index == 11U);
    REQUIRE(t84->timer16_count >= 1U);
    CHECK(t84->timers16[0].capture_vector_index == 5U);
    CHECK(t84->timers16[0].compare_a_vector_index == 6U);
    CHECK(t84->timers16[0].compare_b_vector_index == 7U);
    CHECK(t84->timers16[0].overflow_vector_index == 8U);
    REQUIRE(t84->ac_count >= 1U);
    CHECK(t84->acs[0].vector_index == 12U);

    const auto* t10 = DeviceCatalog::find("ATtiny10");
    REQUIRE(t10 != nullptr);
    REQUIRE(t10->timer16_count == 1U);
    CHECK(t10->timers16[0].tcnt_address == 0x28U);
    CHECK(t10->timers16[0].tccra_address == 0x2EU);
    CHECK(t10->timers16[0].capture_vector_index == 3U);
    CHECK(t10->timers16[0].overflow_vector_index == 4U);
    CHECK(t10->acs[0].vector_index == 7U);

    const auto* t841 = DeviceCatalog::find("ATtiny841");
    REQUIRE(t841 != nullptr);
    REQUIRE(t841->timer16_count == 2U);
    CHECK(t841->timers16[1].timer_index == 2U);
    CHECK(t841->timers16[1].tcnt_address == 0xC6U);
    CHECK(t841->timers16[1].tccra_address == 0xCAU);
    CHECK(t841->timers16[1].overflow_vector_index == 19U);
}

TEST_CASE("Audit P1 [W7-CCL-EVSYS-NVM-USI01]: CCL, EVSYS SWEVENTA, NVMCTRL, and USI match ATDF") {
    const auto* dd14 = DeviceCatalog::find("AVR16DD14");
    REQUIRE(dd14 != nullptr);
    CHECK(dd14->ccl.ctrla_address == 0x1C0U);
    CHECK(dd14->ccl.vector_index == 7U);
    CHECK(dd14->evsys.strobe_address == 0x200U);

    const auto* ea32 = DeviceCatalog::find("AVR64EA32");
    REQUIRE(ea32 != nullptr);
    REQUIRE(ea32->nvm_ctrl_count == 1U);
    CHECK(ea32->nvm_ctrls[0].vector_index == 33U);
    CHECK(ea32->evsys.strobe_address == 0x200U);

    const auto* eb32 = DeviceCatalog::find("AVR32EB32");
    REQUIRE(eb32 != nullptr);
    REQUIRE(eb32->nvm_ctrl_count == 1U);
    CHECK(eb32->nvm_ctrls[0].vector_index == 30U);

    const auto* m169p = DeviceCatalog::find("ATmega169P");
    REQUIRE(m169p != nullptr);
    REQUIRE(m169p->usi_count == 1U);
    CHECK(m169p->usis[0].usicr_address == 0xB8U);
    CHECK(m169p->usis[0].usisr_address == 0xB9U);
    CHECK(m169p->usis[0].usidr_address == 0xBAU);
    CHECK(m169p->usis[0].start_vector_index == 16U);
    CHECK(m169p->usis[0].overflow_vector_index == 17U);

    const auto* t84 = DeviceCatalog::find("ATtiny84");
    REQUIRE(t84 != nullptr);
    REQUIRE(t84->usi_count == 1U);
    CHECK(t84->usis[0].start_vector_index == 15U);
    CHECK(t84->usis[0].overflow_vector_index == 16U);
}

TEST_CASE("Audit P1 [W8-PORT8X-LCD01]: tinyAVR-0/1 PORT8X PIN0CTRL & vectors and ATmega169/329/649 LCD match ATDF") {
    const auto* t1614 = DeviceCatalog::find("ATtiny1614");
    REQUIRE(t1614 != nullptr);
    REQUIRE(t1614->port_count >= 2U);
    CHECK(t1614->ports[0].pin_ctrl_base == 0x410U);
    CHECK(t1614->ports[0].vector_index == 3U);
    CHECK(t1614->ports[1].pin_ctrl_base == 0x430U);
    CHECK(t1614->ports[1].vector_index == 4U);

    const auto* t412 = DeviceCatalog::find("ATtiny412");
    REQUIRE(t412 != nullptr);
    REQUIRE(t412->port_count >= 1U);
    CHECK(t412->ports[0].pin_ctrl_base == 0x410U);
    CHECK(t412->ports[0].vector_index == 3U);

    const auto* m169p = DeviceCatalog::find("ATmega169P");
    REQUIRE(m169p != nullptr);
    REQUIRE(m169p->lcd_count == 1U);
    CHECK(m169p->lcds[0].lcdcra_address == 0xE4U);
    CHECK(m169p->lcds[0].vector_index == 22U);

    const auto* m3290 = DeviceCatalog::find("ATmega3290");
    REQUIRE(m3290 != nullptr);
    REQUIRE(m3290->lcd_count == 1U);
    CHECK(m3290->lcds[0].vector_index == 22U);
}
