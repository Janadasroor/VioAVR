#include "doctest.h"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/xmegadc.hpp"
#include "vioavr/core/xmega_clkctrl.hpp"
#include "vioavr/core/cpu_int.hpp"
#include "vioavr/core/tc.hpp"

using namespace vioavr::core;

TEST_CASE("XMEGA ADC — Conversion timing") {
    auto device = DeviceCatalog::find("ATxmega128A1");
    REQUIRE(device != nullptr);
    REQUIRE(device->adc_xmega_count >= 1);

    XmegaAdc adc(device->adcs_xmega[0]);
    const auto& d = device->adcs_xmega[0];

    // Enable, prescaler=0 (DIV4, divider=16)
    adc.write(d.ctrla_address, 0x01U);
    adc.write(d.prescaler_address, 0x00U);
    adc.write(d.ctrla_address, 0x41U); // STCONV

    // 12-bit * DIV4 = 21 * 4 = 84 cycles. Check before completion.
    adc.tick(50);
    CHECK((adc.read(d.intflags_address) & 0x01U) == 0);

    adc.tick(50);
    CHECK((adc.read(d.intflags_address) & 0x01U) != 0);

    u8 low = adc.read(d.ch0res_address);
    u8 high = adc.read(d.ch0res_address + 1);
    CHECK((static_cast<u16>(high) << 8 | low) <= 4095);
}

TEST_CASE("XMEGA ADC — Register access") {
    auto device = DeviceCatalog::find("ATxmega128A1");
    REQUIRE(device != nullptr);
    XmegaAdc adc(device->adcs_xmega[0]);
    const auto& d = device->adcs_xmega[0];

    CHECK(adc.read(d.ctrla_address) == 0);
    adc.write(d.ctrla_address, 0x03U);
    CHECK(adc.read(d.ctrla_address) == 0x03U);

    adc.write(d.prescaler_address, 0x07U);
    CHECK(adc.read(d.prescaler_address) == 0x07U);

    adc.write(d.cmp_address, 0x34U);
    adc.write(d.cmp_address + 1, 0x12U);
    CHECK(adc.read(d.cmp_address) == 0x34U);
    CHECK(adc.read(d.cmp_address + 1) == 0x12U);
}

TEST_CASE("XMEGA ADC — Free-running") {
    auto device = DeviceCatalog::find("ATxmega128A1");
    REQUIRE(device != nullptr);
    XmegaAdc adc(device->adcs_xmega[0]);
    const auto& d = device->adcs_xmega[0];

    adc.write(d.ctrla_address, 0x03U); // enable + free-run
    adc.write(d.prescaler_address, 0x00U);
    adc.write(d.ctrla_address, 0x43U); // also start
    adc.tick(200);
    CHECK((adc.read(d.intflags_address) & 0x01U) != 0);

    // Clear flag by writing 1 to INTFLAGS bit 0
    adc.write(d.intflags_address, 0x01U);
    CHECK((adc.read(d.intflags_address) & 0x01U) == 0);
}

TEST_CASE("XMEGA ADC — Compare") {
    auto device = DeviceCatalog::find("ATxmega128A1");
    REQUIRE(device != nullptr);
    XmegaAdc adc(device->adcs_xmega[0]);
    const auto& d = device->adcs_xmega[0];

    adc.write(d.ctrla_address, 0x01U);
    adc.write(d.prescaler_address, 0x00U);
    adc.write(d.cmp_address, 0x00U);
    adc.write(d.cmp_address + 1, 0x00U);
    adc.write(d.ctrla_address, 0x41U);
    adc.tick(500);

    // CMP = 0, result >= 0 always → CMPIF should fire
    CHECK((adc.read(d.intflags_address) & 0x10U) != 0);
}

TEST_CASE("XMEGA ADC — Interrupt request") {
    auto device = DeviceCatalog::find("ATxmega128A1");
    REQUIRE(device != nullptr);
    XmegaAdc adc(device->adcs_xmega[0]);
    const auto& d = device->adcs_xmega[0];

    adc.write(d.ctrla_address, 0x01U);
    adc.write(d.prescaler_address, 0x00U);
    adc.write(d.ctrla_address, 0x41U);
    adc.tick(500);

    InterruptRequest req;
    CHECK(adc.pending_interrupt_request(req));
    CHECK(req.vector_index == d.vector_index);

    CHECK(adc.consume_interrupt_request(req));
    CHECK_FALSE(adc.pending_interrupt_request(req));
}

TEST_CASE("XMEGA ADC — CMP and CH0 interrupt independently") {
    auto device = DeviceCatalog::find("ATxmega128A1");
    REQUIRE(device != nullptr);
    XmegaAdc adc(device->adcs_xmega[0]);
    const auto& d = device->adcs_xmega[0];

    // Enable only, no free-run
    adc.write(d.ctrla_address, 0x01U);
    adc.write(d.prescaler_address, 0x00U);
    adc.write(d.cmp_address, 0x00U);
    adc.write(d.cmp_address + 1, 0x00U); // CMP=0, result always >= 0
    adc.write(d.ctrla_address, 0x41U); // STCONV
    adc.tick(500);

    // Both CH0IF and CMPIF should be set
    CHECK((adc.read(d.intflags_address) & 0x01U) != 0);
    CHECK((adc.read(d.intflags_address) & 0x10U) != 0);
}

TEST_CASE("XMEGA ATDF Audit — Representative Headers (A1U, B1, E5)") {
    const auto* a1u = DeviceCatalog::find("ATxmega128A1U");
    REQUIRE(a1u != nullptr);
    CHECK(a1u->flash_page_size == 512U);
    CHECK(a1u->flash_words == 69632U);
    CHECK(a1u->interrupt_vector_count == 127U);
    CHECK(a1u->syscfg.reves_address == 0x0093U);
    CHECK(a1u->prr_address == 0x0070U);
    CHECK(a1u->adcs_xmega[0].muxctrl_address == 0x0221U);
    CHECK(a1u->adcs_xmega[0].ch_intctrl_address == 0x0222U);
    CHECK(a1u->twis8x[0].mctrla_address == 0x0481U);
    CHECK(a1u->twis8x[0].mctrlb_address == 0x0482U);
    CHECK(a1u->twis8x[0].mstatus_address == 0x0484U);
    CHECK(a1u->twis8x[0].mbaud_address == 0x0485U);
    CHECK(a1u->twis8x[0].maddr_address == 0x0486U);
    CHECK(a1u->twis8x[0].mdata_address == 0x0487U);
    CHECK(a1u->evsys.users_address == 0U);

    const auto* b1 = DeviceCatalog::find("ATxmega128B1");
    REQUIRE(b1 != nullptr);
    CHECK(b1->flash_page_size == 256U);
    CHECK(b1->interrupt_vector_count == 81U);
    CHECK(b1->evsys.channel_count == 4U);
    CHECK(b1->adc_xmega_count == 2U);
    CHECK(b1->adcs_xmega[1].ctrla_address == 0x0240U);
    CHECK(b1->adcs_xmega[1].vector_index == 44U);
    CHECK(b1->ac_xmega_count == 2U);
    CHECK(b1->acs_xmega[1].ac0ctrl_address == 0x03C0U);
    CHECK(b1->acs_xmega[1].vector_index == 41U);

    const auto* e5 = DeviceCatalog::find("ATxmega32E5");
    REQUIRE(e5 != nullptr);
    CHECK(e5->flash_page_size == 128U);
    CHECK(e5->flash_words == 18432U);
    CHECK(e5->interrupt_vector_count == 43U);
}

TEST_CASE("XMEGA Runtime — XmegaClkCtrl base, PSADIV/PSBCDIV, and write-once LOCK") {
    XmegaClkCtrl clk(0x40U, 0x41U, 0x42U, 0x43U);
    clk.reset();
    CHECK(clk.read(0x40U) == 0x00U);
    CHECK(clk.cpu_frequency_hz() == 2'000'000U);

    // Select RC32MHz and PSADIV=DIV4 (0x03 << 2 = 0x0C), PSBCDIV=DIV2 (0x01)
    clk.write(0x40U, 0x01U);
    clk.write(0x41U, static_cast<u8>((0x03U << 2) | 0x01U));
    CHECK(clk.cpu_frequency_hz() == 8'000'000U);
    CHECK(clk.per2_frequency_hz() == 4'000'000U);
    CHECK(clk.per4_frequency_hz() == 4'000'000U);

    // Lock is write-once until reset
    clk.write(0x42U, 0x01U);
    CHECK(clk.read(0x42U) == 0x01U);
    clk.write(0x42U, 0x00U);
    CHECK(clk.read(0x42U) == 0x01U);
    clk.write(0x40U, 0x00U);
    CHECK(clk.read(0x40U) == 0x01U);
}

TEST_CASE("XMEGA Runtime — PMIC CTRLA mask vs AVR8X CPUINT mask") {
    const auto* a1u = DeviceCatalog::find("ATxmega128A1U");
    REQUIRE(a1u != nullptr);
    CpuInt pmic(a1u->cpu_ints[0]);
    pmic.write(a1u->cpu_ints[0].ctrla_address, 0xFFU);
    CHECK(pmic.read(a1u->cpu_ints[0].ctrla_address) == 0xC7U);

    const auto* m4809 = DeviceCatalog::find("ATmega4809");
    REQUIRE(m4809 != nullptr);
    CpuInt cpuint(m4809->cpu_ints[0]);
    cpuint.write(m4809->cpu_ints[0].ctrla_address, 0xFFU);
    CHECK(cpuint.read(m4809->cpu_ints[0].ctrla_address) == 0x61U);
}

TEST_CASE("XMEGA Runtime — Tc CLKSEL DIV1 and XmegaAdc non-aliasing registers") {
    const auto* a1u = DeviceCatalog::find("ATxmega128A1U");
    REQUIRE(a1u != nullptr);

    // Tc::get_clk_sel() reads full 4-bit CLKSEL field (DIV1 = 0x01)
    Tc tc("TCC0", a1u->timers_tc[0]);
    tc.reset();
    tc.write(a1u->timers_tc[0].ctrla_address, 0x01U);
    CHECK(tc.read(a1u->timers_tc[0].ctrla_address) == 0x01U);
    tc.tick(5);
    CHECK(tc.read(a1u->timers_tc[0].cnt_address) == 5U);

    // XmegaAdc registers do not alias
    const auto& d = a1u->adcs_xmega[0];
    XmegaAdc adc(d);
    adc.write(d.ctrlb_address, 0x12U);
    adc.write(d.muxctrl_address, 0x34U);
    adc.write(d.refctrl_address, 0x56U);
    adc.write(d.ch_intctrl_address, 0x78U);
    adc.write(d.evctrl_address, 0x9AU);
    CHECK(adc.read(d.ctrlb_address) == 0x12U);
    CHECK(adc.read(d.muxctrl_address) == 0x34U);
    CHECK(adc.read(d.refctrl_address) == 0x56U);
    CHECK(adc.read(d.ch_intctrl_address) == 0x78U);
    CHECK(adc.read(d.evctrl_address) == 0x9AU);
    CHECK(adc.read(d.intflags_address) == 0x00U);
}
