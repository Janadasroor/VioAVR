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
        0xAF0FU, // STS 0x7F, r16
        0xA73FU, // LDS r19, 0x7F
    };
    bus.load_flash(prog);
    machine->reset();
    cpu.set_register(16U, 0x5AU);

    for (size_t i = 0; i < prog.size(); ++i) {
        cpu.step();
    }
    CHECK(bus.read_data(0x40U) == 0x5AU);
    CHECK(cpu.registers()[17] == 0x5AU);
    CHECK(bus.read_data(0x4FU) == 0x5AU);
    CHECK(cpu.registers()[18] == 0x5AU);
    CHECK(bus.read_data(0x7FU) == 0x5AU);
    CHECK(cpu.registers()[19] == 0x5AU);
    CHECK(cpu.program_counter() == prog.size());
    CHECK(cpu.cycles() == prog.size() * 2U);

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
    CHECK(d84.timers16[0].input_capture_vector_index == 5U);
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
    bus85.tick_peripherals(100);
    CHECK((bus85.read_data(0x47U) & 0x01U) != 0U);
}
