#include "doctest.h"
#include "vioavr/core/adc.hpp"
#include "vioavr/core/machine.hpp"

using namespace vioavr::core;

namespace {

u16 run_adc0_conversion(Machine& m) {
    auto& bus = m.bus();
    const auto& desc = bus.device().adcs[0];
    // Select AVCC (REFS0 = 1) and channel 0
    bus.write_data(desc.admux_address, 0x40U);
    // Enable ADC (ADEN = 1) and start single conversion (ADSC = 1)
    bus.write_data(desc.adcsra_address, static_cast<u8>(desc.aden_mask | desc.adsc_mask));
    // Step until ADSC clears (bounded loop)
    for (int i = 0; i < 400; ++i) {
        (void)m.step();
        if ((bus.read_data(desc.adcsra_address) & desc.adsc_mask) == 0U) {
            break;
        }
    }
    const u8 lo = bus.read_data(desc.adcl_address);
    const u8 hi = bus.read_data(desc.adch_address);
    return static_cast<u16>((static_cast<u16>(hi) << 8U) | lo);
}

}  // namespace

TEST_CASE("Machine binds analog_signal_bank_ to classic ATmega328P Adc") {
    auto m = Machine::create_for_device("ATmega328P");
    REQUIRE(m != nullptr);
    m->reset();

    auto adcs = m->peripherals_of_type<Adc>();
    REQUIRE(!adcs.empty());
    Adc* adc0 = adcs.front();
    adc0->set_vref(5.0);

    // Drive ADC0 via Machine::analog_signal_bank() (2.5 V / 5.0 V * 1024 = 512)
    m->analog_signal_bank().set_voltage(0U, 2.5);
    const u16 code_bank_mid = run_adc0_conversion(*m);
    CHECK(code_bank_mid == doctest::Approx(512).epsilon(1));

    // Verify updates including 0.0 V are honored through analog_signal_bank()
    m->analog_signal_bank().set_voltage(0U, 0.0);
    const u16 code_bank_zero = run_adc0_conversion(*m);
    CHECK(code_bank_zero == 0U);

    // Legacy set_channel_voltage() still works on Machine-owned Adc
    adc0->set_channel_voltage(0U, 1.25);
    const u16 code_local = run_adc0_conversion(*m);
    CHECK(code_local == doctest::Approx(256).epsilon(1));
}
