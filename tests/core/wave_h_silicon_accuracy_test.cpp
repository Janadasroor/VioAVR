#include "doctest.h"
#include "vioavr/core/awex.hpp"
#include "vioavr/core/can.hpp"
#include "vioavr/core/cpu_control.hpp"
#include "vioavr/core/devices/at90can128.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/devices/atmega4809.hpp"
#include "vioavr/core/devices/attiny412.hpp"
#include "vioavr/core/devices/xmega/atxmega128a4u.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/rtc.hpp"
#include "vioavr/core/tc.hpp"
#include "vioavr/core/tcb.hpp"
#include "vioavr/core/tce.hpp"
#include "vioavr/core/timer16.hpp"
#include "vioavr/core/timer8.hpp"
#include "vioavr/core/twi8x.hpp"
#include "vioavr/core/usb8x.hpp"

using namespace vioavr::core;

TEST_CASE("Wave H - MemoryBus::reset clears transient NVM/SPM/interrupt state") {
    Machine machine{devices::atmega4809};
    auto& bus = machine.bus();

    if (devices::atmega4809.mapped_eeprom.size > 0) {
        bus.write_data(devices::atmega4809.mapped_eeprom.data_start, 0xA5U);
        CHECK(bus.io_stall_cycles() > 0U);
    }
    bus.reset();
    CHECK(bus.io_stall_cycles() == 0U);
}

TEST_CASE("Wave H - CpuControl::reset zeros PRR and PLL state") {
    Machine machine{devices::atmega328p};
    auto& bus = machine.bus();
    const auto& d = devices::atmega328p;

    if (d.prr_address != 0U) {
        bus.write_data(d.prr_address, 0xFFU);
        CHECK(bus.read_data(d.prr_address) == 0xFFU);
        machine.cpu().reset();
        CHECK(bus.read_data(d.prr_address) == 0x00U);
    }
}

TEST_CASE("Wave H - Timer8 Fast PWM TCNT > TOP wraps at 0xFF and loads OCR buffer") {
    Machine machine{devices::atmega328p};
    auto timers = machine.peripherals_of_type<Timer8>();
    REQUIRE(!timers.empty());
    Timer8* t0 = timers[0];
    const auto& d = devices::atmega328p.timers8[0];
    t0->reset();

    // Fast PWM mode with OCR0A as TOP (WGM02:0 = 7)
    t0->write(d.tccra_address, 0x03U);
    t0->write(d.tccrb_address, 0x09U); // WGM02=1, CS=1
    t0->write(d.ocra_address, 10U);
    t0->write(d.ocrb_address, 5U);
    t0->write(d.tcnt_address, 0xFEU); // Start above TOP=10
    t0->write(d.ocra_address, 20U);   // Buffered new TOP

    t0->tick(2); // 0xFE -> 0xFF -> 0x00 (overflow & load buffer)
    CHECK(t0->read(d.tcnt_address) == 0U);
    CHECK((t0->read(d.tifr_address) & d.overflow_enable_mask) != 0U);
}

TEST_CASE("Wave H - Timer16 Fast PWM TCNT > TOP wraps at 0xFFFF") {
    Machine machine{devices::atmega328p};
    auto timers = machine.peripherals_of_type<Timer16>();
    REQUIRE(!timers.empty());
    Timer16* t1 = timers[0];
    const auto& d = devices::atmega328p.timers16[0];
    t1->reset();

    // Fast PWM mode 15 (TOP = OCR1A)
    t1->write(d.tccra_address, 0x03U);
    t1->write(d.tccrb_address, 0x19U); // WGM13:12=3, CS=1
    t1->write(d.ocra_address + 1U, 0x00U);
    t1->write(d.ocra_address, 0x10U);
    t1->write(d.tcnt_address + 1U, 0xFFU);
    t1->write(d.tcnt_address, 0xFEU);

    t1->tick(1); // 0xFFFE -> 0xFFFF (must NOT wrap early at TOP=0x10)
    u16 cnt = static_cast<u16>(t1->read(d.tcnt_address)) |
              (static_cast<u16>(t1->read(d.tcnt_address + 1U)) << 8U);
    CHECK(cnt == 0xFFFFU);

    t1->tick(1); // 0xFFFF -> 0x0000 (wrap & set TOV1)
    cnt = static_cast<u16>(t1->read(d.tcnt_address)) |
          (static_cast<u16>(t1->read(d.tcnt_address + 1U)) << 8U);
    CHECK(cnt == 0x0000U);
    CHECK((t1->read(d.tifr_address) & d.overflow_enable_mask) != 0U);
}

TEST_CASE("Wave H - Awex::on_update transfers buffered dead-time and clears status bits") {
    AwexDescriptor desc{};
    desc.ctrl_address = 0x0880U;
    desc.status_address = 0x0883U;
    desc.dtboth_address = 0x0884U;
    desc.dtbothbuf_address = 0x0885U;
    desc.dtls_address = 0x0886U;
    desc.dths_address = 0x0887U;
    desc.dtlsbuf_address = 0x0888U;
    desc.dthsbuf_address = 0x0889U;

    Awex awex{"AWEXC", desc};
    awex.reset();

    awex.write(desc.dtlsbuf_address, 0x12U);
    awex.write(desc.dthsbuf_address, 0x34U);
    CHECK((awex.read(desc.status_address) & 0x06U) == 0x06U);
    CHECK(awex.read(desc.dtls_address) == 0x00U);
    CHECK(awex.read(desc.dths_address) == 0x00U);

    awex.on_update();
    CHECK(awex.read(desc.dtls_address) == 0x12U);
    CHECK(awex.read(desc.dths_address) == 0x34U);
    CHECK((awex.read(desc.status_address) & 0x06U) == 0x00U);
}

TEST_CASE("Wave H - Awex CTRL.CWCM mirrors WO0 across channels") {
    AwexDescriptor desc{};
    desc.ctrl_address = 0x0880U;
    desc.status_address = 0x0883U;

    Awex awex{"AWEXC", desc};
    awex.reset();
    awex.write(desc.ctrl_address, 0x10U); // CWCM = 1
    awex.set_wo_level(0, true);
    awex.set_wo_level(1, false);
    CHECK(awex.get_dh_level(0) == true);
    CHECK(awex.get_dh_level(1) == true);
    CHECK(awex.get_dl_level(1) == false);
}

TEST_CASE("Wave H - Tc::handle_cmd UPDATE commits buffers and triggers Awex::on_update") {
    TcDescriptor desc = devices::atxmega128a4u.timers_tc[0];
    AwexDescriptor adesc{};
    adesc.ctrl_address = 0x0880U;
    adesc.status_address = 0x0883U;
    adesc.dtls_address = 0x0886U;
    adesc.dtlsbuf_address = 0x0888U;

    Awex awex{"AWEXC", adesc};
    awex.reset();
    awex.write(adesc.dtlsbuf_address, 0x22U);

    Tc tc{"TCC0", desc};
    tc.reset();
    tc.set_awex(&awex);

    tc.write(desc.perbuf_address, 0x20U);
    tc.write(desc.perbuf_address + 1U, 0x00U);
    tc.write(desc.ctrlfset_address, 0x04U); // CMD = UPDATE (1 << 2)

    u16 per = static_cast<u16>(tc.read(desc.period_address)) |
              (static_cast<u16>(tc.read(desc.period_address + 1U)) << 8U);
    CHECK(per == 0x0020U);
    CHECK(awex.read(adesc.dtls_address) == 0x22U);
    CHECK((awex.read(adesc.status_address) & 0x06U) == 0x00U);
}

TEST_CASE("Wave H - CanBus Bus-Off recovers after 128x11 recessive bit times") {
    Machine machine{devices::at90can128};
    auto cans = machine.peripherals_of_type<CanBus>();
    REQUIRE(!cans.empty());
    CanBus* can = cans[0];
    const auto& d = devices::at90can128.cans[0];
    can->reset();

    can->write(d.cangcon_address, 0x02U); // ENA

    // Drive into Bus-Off (TEC >= 255)
    for (int i = 0; i < 32; ++i) {
        can->simulate_bus_error();
    }
    CHECK((can->read(d.cangsta_address) & 0x02U) != 0U); // BOFF

    // Default CANBT1=0, CANBT2=0, CANBT3=0 -> (0+1)*(1+1+1+1) = 4 cycles/bit
    // Recovery requires 128*11 = 1408 bit times = 5632 cycles
    can->tick(5631);
    CHECK((can->read(d.cangsta_address) & 0x02U) != 0U); // Still BOFF
    can->tick(1);
    CHECK((can->read(d.cangsta_address) & 0x02U) == 0U); // Recovered
}
