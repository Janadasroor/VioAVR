#include "doctest.h"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/ext_interrupt.hpp"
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
