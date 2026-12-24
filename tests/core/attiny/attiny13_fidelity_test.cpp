#include "vioavr/core/ac8x.hpp"
#include "vioavr/core/dac8x.hpp"
#include "vioavr/core/vref.hpp"
#include "doctest.h"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/devices/attiny13.hpp"

using namespace vioavr::core;

TEST_CASE("ATtiny13 — GPIO basic output") {
    auto machine = Machine::create_for_device("ATtiny13");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    auto& mux = machine->pin_mux();
    const auto& d = bus.device();

    bus.write_data(d.ports[0].ddr_address, 0x01U);
    bus.write_data(d.ports[0].port_address, 0x01U);

    auto state = mux.get_state(1, 0);
    CHECK(state.is_output);
    CHECK(state.drive_level);
}

TEST_CASE("ATtiny13 — Timer8 counts + overflow") {
    auto machine = Machine::create_for_device("ATtiny13");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    const auto& d = bus.device();
    const auto& t0 = d.timers8[0];

    bus.write_data(t0.tcnt_address, 0xFEU);
    bus.write_data(t0.tccrb_address, 0x01U);
    bus.tick_peripherals(5);

    CHECK((bus.read_data(t0.tifr_address) & 0x02U) != 0U); // TOV0 = bit 1
}

TEST_CASE("ATtiny13 — ADC conversion") {
    auto machine = Machine::create_for_device("ATtiny13");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    const auto& d = bus.device();

    bus.write_data(0x27U, 0x00U);
    bus.write_data(0x26U, 0xC0U);
    for (int i = 0; i < 50; ++i)
        bus.tick_peripherals(10);

    CHECK((bus.read_data(0x26U) & 0x10U) != 0U);
    CHECK((bus.read_data(0x26U) & 0x40U) == 0U);
}

TEST_CASE("AVR8L Regression — 1-word LDS/STS, CCP addresses, and ATtiny26 SPH") {
    auto machine = Machine::create_for_device("ATtiny10");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    auto& cpu = machine->cpu();
    const auto& d = bus.device();

    CHECK(d.is_avr8l == true);
    CHECK(d.ccp_address == 0x3CU);

    // ATtiny10: SRAM starts at 0x40. Program:
    //   0: 0xA900 -> STS 0x40, r16
    //   1: 0xA110 -> LDS r17, 0x40
    //   2: 0xA91F -> STS 0x4F, r17
    //   3: 0xA12F -> LDS r18, 0x4F
    //   4: 0xA920 -> STS 0x40, r18 (sanity)
    //   5: 0xAF0F -> STS 0x7F, r16 (edge of 0x40..0x7F)
    //   6: 0xA73F -> LDS r19, 0x7F
    //   7: 0x9408 -> SEI (stop marker)
    std::vector<u16> prog = {
        0xA900U, // STS 0x40, r16
        0xA110U, // LDS r17, 0x40
        0xA91FU, // STS 0x4F, r17
        0xA12FU, // LDS r18, 0x4F
        0xAB0FU, // STS 0x5F, r16 (top of ATtiny10 32-byte SRAM)
        0xA33FU, // LDS r19, 0x5F
    };
    bus.load_flash(prog);
    machine->reset();
    cpu.write_register(16U, 0x5AU);

    for (size_t i = 0; i < prog.size(); ++i) {
        cpu.step();
    }
    CHECK(bus.read_data(0x40U) == 0x5AU);
    CHECK(cpu.registers()[17] == 0x5AU);
    CHECK(bus.read_data(0x4FU) == 0x5AU);
    CHECK(cpu.registers()[18] == 0x5AU);
    CHECK(bus.read_data(0x5FU) == 0x5AU);
    CHECK(cpu.registers()[19] == 0x5AU);
    CHECK(cpu.program_counter() == prog.size());
    CHECK(cpu.cycles() == prog.size() * 1U); // 1 cycle per Atmel-0856L / DS40002198A

    // ATtiny1634 CCP address = 0x4F (I/O 0x2F + 0x20)
    auto m1634 = Machine::create_for_device("ATtiny1634");
    REQUIRE(m1634 != nullptr);
    CHECK(m1634->bus().device().ccp_address == 0x4FU);

    // ATtiny26 has 1-byte SP only (no SPH)
    auto m26 = Machine::create_for_device("ATtiny26");
    REQUIRE(m26 != nullptr);
    CHECK(m26->bus().device().sph_address == 0x0U);
}

TEST_CASE("Classic ATtiny Regression — vectors, TIFR/TIMSK, ADCL/ADCH, and ATtiny85 PLLCSR") {
    for (const char* name : {"ATtiny13", "ATtiny13A"}) {
        auto m = Machine::create_for_device(name);
        REQUIRE(m != nullptr);
        CHECK(m->bus().device().timers8[0].overflow_vector_index == 3U);
        CHECK(m->bus().device().timers8[0].compare_a_vector_index == 6U);
        CHECK(m->bus().device().timers8[0].compare_b_vector_index == 7U);
    }

    for (const char* name : {"ATtiny2313", "ATtiny2313A", "ATtiny4313",
                             "ATtiny261", "ATtiny261A", "ATtiny461",
                             "ATtiny461A", "ATtiny861", "ATtiny861A",
                             "ATtiny25", "ATtiny45"}) {
        auto m = Machine::create_for_device(name);
        REQUIRE(m != nullptr);
        CHECK(m->bus().device().timers8[0].tifr_address == 0x58U);
        CHECK(m->bus().device().timers8[0].timsk_address == 0x59U);
    }

    auto m84a = Machine::create_for_device("ATtiny84A");
    REQUIRE(m84a != nullptr);
    const auto& d84 = m84a->bus().device();
    CHECK(d84.adcs[0].adcl_address == 0x24U);
    CHECK(d84.adcs[0].adch_address == 0x25U);
    CHECK(d84.acs[0].vector_index == 12U);
    CHECK(d84.timers8[0].compare_a_vector_index == 9U);
    CHECK(d84.timers8[0].compare_b_vector_index == 10U);
    CHECK(d84.timers8[0].overflow_vector_index == 11U);
    CHECK(d84.timers16[0].capture_vector_index == 5U);
    CHECK(d84.timers16[0].compare_a_vector_index == 6U);
    CHECK(d84.timers16[0].compare_b_vector_index == 7U);
    CHECK(d84.timers16[0].overflow_vector_index == 8U);

    auto m85 = Machine::create_for_device("ATtiny85");
    REQUIRE(m85 != nullptr);
    const auto& d85 = m85->bus().device();
    CHECK(d85.adcs[0].adcl_address == 0x24U);
    CHECK(d85.adcs[0].adch_address == 0x25U);
    CHECK(d85.acs[0].vector_index == 7U);
    CHECK(d85.pllcsr_address == 0x47U);

    // Enable PLLE (bit 1) on ATtiny85 PLLCSR -> PLOCK (bit 0) asserts
    auto& bus85 = m85->bus();
    bus85.write_data(0x47U, 0x02U);
    bus85.tick_peripherals(16000);
    CHECK((bus85.read_data(0x47U) & 0x01U) != 0U);
}

TEST_CASE("tinyAVR 0/1/2 Regression — RESRDY latch, VRef AC0, TCAROUTEA, REVID, DAC /256") {
    // 1. All 12 tinyAVR 2-series have SYSCFG.REVID = 0x0F01 and VRef is_tiny2
    for (const char* name : {"ATtiny424", "ATtiny426", "ATtiny427",
                             "ATtiny824", "ATtiny826", "ATtiny827",
                             "ATtiny1624", "ATtiny1626", "ATtiny1627",
                             "ATtiny3224", "ATtiny3226", "ATtiny3227"}) {
        auto m = Machine::create_for_device(name);
        REQUIRE(m != nullptr);
        CHECK(m->bus().device().syscfg.reves_address == 0x0F01U);
        CHECK(m->bus().device().vref.is_tiny2 == true);
    }

    // 2. ATtiny1626 PORTMUX.TCAROUTEA = 0x5E4 and default WO0..WO5 = {0,1,2,3,4,5}
    auto m1626 = Machine::create_for_device("ATtiny1626");
    REQUIRE(m1626 != nullptr);
    const auto& pm = m1626->bus().device().portmux;
    CHECK(pm.tcaroutea_address == 0x5E4U);
    for (int i = 0; i < 6; ++i) {
        CHECK(pm.tca_wo_pin_bit[i] == i);
    }

    // 3. VRef tinyAVR 2-series AC0REFSEL: {0,1,2,3,7} -> {1.024, 2.048, 2.5, 4.096, AVDD}
    VrefDescriptor vd{};
    vd.ctrla_address = 0xA0U;
    vd.ctrlb_address = 0xA1U;
    vd.is_tiny2 = true;
    VRef vref(vd);
    vref.write(0xA0U, 0x00U); CHECK(vref.ac0_reference_voltage(3.3) == doctest::Approx(1.024));
    vref.write(0xA0U, 0x01U); CHECK(vref.ac0_reference_voltage(3.3) == doctest::Approx(2.048));
    vref.write(0xA0U, 0x02U); CHECK(vref.ac0_reference_voltage(3.3) == doctest::Approx(2.500));
    vref.write(0xA0U, 0x03U); CHECK(vref.ac0_reference_voltage(3.3) == doctest::Approx(4.096));
    vref.write(0xA0U, 0x07U); CHECK(vref.ac0_reference_voltage(3.3) == doctest::Approx(3.300));

    // 4. Dac8x uses /256.0 (full scale 255 -> 255/256 * Vref)
    Dac8xDescriptor dd{};
    dd.ctrla_address = 0x06A0U;
    dd.data_address = 0x06A1U;
    Dac8x dac(dd, 0U);
    dac.set_vref(2.56);
    dac.write(0x06A1U, 0xFFU);
    CHECK(dac.output_voltage() == doctest::Approx(2.55));
}

TEST_CASE("ATtiny85 Regression — TCCR1 (0x50) not shadowed by TCNT1H") {
    auto m = Machine::create_for_device("ATtiny85");
    REQUIRE(m != nullptr);
    auto& bus = m->bus();
    // Write a distinct value to TCCR1 (0x50) and verify readback is TCCR1, not temp_
    bus.write_data(0x50U, 0x61U); // PWM1A | CS10
    CHECK(bus.read_data(0x50U) == 0x61U);
    bus.write_data(0x50U, 0x43U);
    CHECK(bus.read_data(0x50U) == 0x43U);
}

TEST_CASE("ATtiny1616 Regression — PORTMUX, TCD0 pins, DAC0 OUTEN+VREF, and AC0 DACREF+VREF") {
    auto m = Machine::create_for_device("ATtiny1616");
    REQUIRE(m != nullptr);
    const auto& d = m->bus().device();

    // Distinct PORTMUX registers (CTRLA/B/C/D)
    CHECK(d.portmux.evoutroutea_address == 0x200U);
    CHECK(d.portmux.twispiroutea_address == 0x201U);
    CHECK(d.portmux.usartroutea_address == 0x0U);
    CHECK(d.portmux.tcaroutea_address == 0x202U);
    CHECK(d.portmux.tcbroutea_address == 0x203U);

    // TCD0 WOA/WOB mapped to PORTA PA4/PA5
    CHECK(d.timers_tcd[0].woa_pin_address == 0x0404U);
    CHECK(d.timers_tcd[0].woa_pin_bit == 4U);
    CHECK(d.timers_tcd[0].wob_pin_address == 0x0404U);
    CHECK(d.timers_tcd[0].wob_pin_bit == 5U);

    // DAC0 out pin mapped to PA6
    CHECK(d.dacs8x[0].out_pin_address == 0x0404U);
    CHECK(d.dacs8x[0].out_pin_bit == 6U);

    // Live VREF -> DAC0 output voltage scaling
    VrefDescriptor vd{};
    vd.ctrla_address = 0xA0U;
    vd.ctrlb_address = 0xA1U;
    VRef vref(vd);
    vref.write(0xA0U, 0x20U); // ADC0REFSEL = 2 -> 2.5 V

    Dac8xDescriptor dd{};
    dd.ctrla_address = 0x6A0U;
    dd.data_address = 0x6A1U;
    dd.out_pin_address = 0x0404U;
    dd.out_pin_bit = 6U;
    Dac8x dac(dd, 0U);
    dac.set_vref(5.0);
    dac.set_vref_peripheral(&vref);
    dac.write(0x6A0U, 0x41U); // OUTEN | ENABLE
    dac.write(0x6A1U, 0x80U); // 128 / 256 * 2.5 V = 1.25 V
    dac.tick(1);
    CHECK(dac.output_voltage() == doctest::Approx(1.25));
}
