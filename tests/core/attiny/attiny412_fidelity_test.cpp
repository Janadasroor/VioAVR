#include "doctest.h"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/device.hpp"
#include "vioavr/core/devices/attiny412.hpp"
#include "vioavr/core/devices/attiny3217.hpp"
#include "vioavr/core/devices/attiny11.hpp"
#include "vioavr/core/devices/attiny441.hpp"
#include "vioavr/core/devices/attiny1626.hpp"
#include "vioavr/core/devices/attiny424.hpp"
#include "vioavr/core/devices/attiny1627.hpp"
#include "vioavr/core/devices/attiny1616.hpp"
#include "vioavr/core/devices/attiny406.hpp"
#include "vioavr/core/devices/attiny1634.hpp"
#include "vioavr/core/devices/attiny167.hpp"
#include "vioavr/core/devices/attiny10.hpp"
#include "vioavr/core/devices/attiny40.hpp"
#include "vioavr/core/devices/attiny861.hpp"
#include "vioavr/core/devices/attiny828.hpp"
#include "vioavr/core/devices/attiny20.hpp"
#include "vioavr/core/devices/attiny15.hpp"
#include "vioavr/core/devices/attiny841.hpp"
#include "vioavr/core/devices/attiny85.hpp"
#include "vioavr/core/devices/attiny13a.hpp"

using namespace vioavr::core;

TEST_CASE("ATtiny412 — GPIO DIRSET/CLR/TGL aliases") {
    PinMux pm{6};
    GpioPort port{devices::attiny412.ports[0], pm};
    port.reset();

    const auto& desc = devices::attiny412.ports[0];

    port.write(desc.dirset_address, 0xAAU);
    CHECK(port.read(desc.ddr_address) == 0xAAU);

    port.write(desc.dirclr_address, 0x0AU);
    CHECK(port.read(desc.ddr_address) == 0xA0U);

    port.write(desc.dirtgl_address, 0xFFU);
    CHECK(port.read(desc.ddr_address) == 0x5FU);
}

TEST_CASE("ATtiny412 — GPIO OUTSET/CLR/TGL") {
    PinMux pm{6};
    GpioPort port{devices::attiny412.ports[0], pm};
    port.reset();

    const auto& desc = devices::attiny412.ports[0];

    port.write(desc.outset_address, 0x33U);
    CHECK(port.read(desc.port_address) == 0x33U);

    port.write(desc.outclr_address, 0x03U);
    CHECK(port.read(desc.port_address) == 0x30U);

    port.write(desc.outtgl_address, 0xF0U);
    CHECK(port.read(desc.port_address) == 0xC0U);
}

TEST_CASE("ATtiny412 — TCA basic PWM via full Machine") {
    auto machine = Machine::create_for_device("ATtiny412");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    auto& mux = machine->pin_mux();

    const auto& tca_desc = devices::attiny412.timers_tca[0];

    bus.write_data(tca_desc.ctrla_address, 0x01U);
    bus.write_data(tca_desc.period_address, 0xFFU);
    bus.write_data(tca_desc.period_address + 1, 0x00U);
    bus.write_data(tca_desc.cmp0_address, 0x40U);
    bus.write_data(tca_desc.cmp0_address + 1, 0x00U);
    bus.write_data(tca_desc.ctrlb_address, 0x13U); // CMP0EN | WGMODE=SINGLESLOPE

    bus.tick_peripherals(512);

    // ATtiny412: WO0 maps to PA3 (tca_wo_pin_bit[0] = 3)
    auto state = mux.get_state(0, 3);
    CHECK(state.owner == PinOwner::timer);
}

TEST_CASE("ATtiny ATDF audit — VPORT base addresses and 2-series ADC0/AC0/CCL mappings") {
    // 1. ATtiny412 VPORTA mapped at 0x0000 (DIR=0x00, OUT=0x01)
    {
        auto m = Machine::create_for_device("ATtiny412");
        REQUIRE(m != nullptr);
        auto& bus = m->bus();
        bus.write_data(0x0000U, 0x08U);
        bus.write_data(0x0001U, 0x08U);
        CHECK(bus.read_data(0x0000U) == 0x08U);
        CHECK(bus.read_data(0x0001U) == 0x08U);
        CHECK(bus.read_data(0x0404U) == 0x08U); // Mirrors PORTA.OUT
    }

    // 2. ATtiny1616 VPORTA/B/C mapped at 0x0000/0x0004/0x0008
    {
        auto m = Machine::create_for_device("ATtiny1616");
        REQUIRE(m != nullptr);
        auto& bus = m->bus();
        bus.write_data(0x0004U, 0x01U); // VPORTB.DIR
        bus.write_data(0x0005U, 0x01U); // VPORTB.OUT
        CHECK(bus.read_data(0x0424U) == 0x01U); // Mirrors PORTB.OUT
        bus.write_data(0x0008U, 0x02U); // VPORTC.DIR
        bus.write_data(0x0009U, 0x02U); // VPORTC.OUT
        CHECK(bus.read_data(0x0444U) == 0x02U); // Mirrors PORTC.OUT
    }

    // 3. ATtiny1626 AC0.DACREF (0x684), ADC0.RESULT (0x610), and CCL.SEQCTRL1 (0x1C2)
    {
        auto m = Machine::create_for_device("ATtiny1626");
        REQUIRE(m != nullptr);
        auto& bus = m->bus();

        // AC0.DACREF writable and drives comparator negative threshold (VREF.CTRLA AC0REFSEL = AVDD)
        bus.write_data(0xA0U, 0x07U);
        bus.write_data(0x684U, 128U);
        CHECK(bus.read_data(0x684U) == 128U); // ~2.50 V with 5.0 V Vref

        // Verify AC0 compares AIN0 (2.5V+ / 1.0V-) against DACREF (~2.50 V)
        m->analog_signal_bank().set_voltage(0, 3.0);
        bus.write_data(0x682U, 0x03U); // MUXNEG = DACREF (0x03), MUXPOS = AIN0 (0x00)
        bus.write_data(0x680U, 0x01U); // AC0 ENABLE
        bus.tick_peripherals(4);
        CHECK((bus.read_data(0x687U) & 0x10U) != 0U); // CMPSTATE high (3.0 > 2.5)

        m->analog_signal_bank().set_voltage(0, 1.0);
        bus.tick_peripherals(4);
        CHECK((bus.read_data(0x687U) & 0x10U) == 0U); // CMPSTATE low (1.0 < 2.5)

        // ADC0.RESULT mapped at 0x610 (reads conversion from analog_signal_bank)
        m->analog_signal_bank().set_voltage(1, 2.5);
        bus.write_data(0x602U, 0x10U); // CTRLC: VREFSEL = VDD (5.0 V)
        bus.write_data(0x60CU, 0x01U); // MUXPOS: AIN1
        bus.write_data(0x600U, 0x01U); // CTRLA: ENABLE
        bus.write_data(0x60AU, 0x11U); // COMMAND: MODE=SINGLE_12BIT | START
        bus.tick_peripherals(2000);
        const u16 adc_res = static_cast<u16>(bus.read_data(0x610U)) |
                            (static_cast<u16>(bus.read_data(0x611U)) << 8U);
        CHECK(adc_res >= 2035U);
        CHECK(adc_res <= 2060U);

        // CCL.SEQCTRL1 mapped at 0x1C2
        bus.write_data(0x1C2U, 0x05U);
        CHECK(bus.read_data(0x1C2U) == 0x05U);
    }

    // 4. ATtiny3227 descriptor spot-check (VPORT, ADC0.RESULT, AC0.DACREF, CCL.SEQCTRL1)
    {
        auto m = Machine::create_for_device("ATtiny3227");
        REQUIRE(m != nullptr);
        auto& bus = m->bus();
        bus.write_data(0x0000U, 0x04U);
        bus.write_data(0x0001U, 0x04U);
        CHECK(bus.read_data(0x0404U) == 0x04U);
        bus.write_data(0x684U, 64U);
        CHECK(bus.read_data(0x684U) == 64U);
    }
}

TEST_CASE("tinyAVR 2-series EVSYS — CHANNEL, SWEVENTA, and AC0 -> EVSYS -> TCA0 routing") {
    // 1. ATtiny1626 EVSYS: CHANNEL0..5, SWEVENTA, AC0 (0x20) -> CH0 -> USERTCA0CNTA (0x1AE)
    {
        auto m = Machine::create_for_device("ATtiny1626");
        REQUIRE(m != nullptr);
        auto& bus = m->bus();

        // Write/read CHANNEL0..5 (0x190..0x195)
        bus.write_data(0x190U, 0x20U); // CH0 = AC0_OUT
        CHECK(bus.read_data(0x190U) == 0x20U);
        bus.write_data(0x195U, 0x10U); // CH5 = CCL_LUT0
        CHECK(bus.read_data(0x195U) == 0x10U);

        // Route CH0 (value 1) to USERTCA0CNTA (0x1AE)
        bus.write_data(0x1AEU, 0x01U);
        CHECK(bus.read_data(0x1AEU) == 0x01U);

        // Configure TCA0 to count on EVSYS input A (EVCTRL: CNTAEI=1, EVACTA=POSEDGE)
        bus.write_data(0xA06U, 0x00U);
        bus.write_data(0xA20U, 0x00U); // CNT = 0
        bus.write_data(0xA21U, 0x00U);
        bus.write_data(0xA26U, 0xFFU); // PER = 255
        bus.write_data(0xA27U, 0x00U);
        bus.write_data(0xA09U, 0x01U); // EVCTRL: CNTAEI = 1
        bus.write_data(0xA00U, 0x01U); // CTRLA: ENABLE

        // Drive AC0 above/below DACREF (~2.5 V with VREF.CTRLA AC0REFSEL = AVDD) -> triggers CH0 -> increments TCA0.CNT!
        bus.write_data(0xA0U, 0x07U);
        bus.write_data(0x684U, 128U);  // DACREF ~2.5 V
        bus.write_data(0x682U, 0x03U); // MUXNEG = DACREF, MUXPOS = AIN0
        bus.write_data(0x680U, 0x01U); // AC0 ENABLE
        m->analog_signal_bank().set_voltage(0, 1.0);
        bus.tick_peripherals(4);
        const u8 cnt_before = bus.read_data(0xA20U);

        m->analog_signal_bank().set_voltage(0, 3.5);
        bus.tick_peripherals(4);
        CHECK(bus.read_data(0xA20U) > cnt_before);

        // Return AC0 low so channel idles low, then SWEVENTA (0x180) pulses CH0
        m->analog_signal_bank().set_voltage(0, 1.0);
        bus.tick_peripherals(4);
        const u8 cnt_pre_sw = bus.read_data(0xA20U);
        bus.write_data(0x180U, 0x01U);
        CHECK(bus.read_data(0xA20U) > cnt_pre_sw);
    }

    // 2. ATtiny3227 (24-pin) spot-check
    {
        auto m = Machine::create_for_device("ATtiny3227");
        REQUIRE(m != nullptr);
        auto& bus = m->bus();
        bus.write_data(0x190U, 0x20U);
        CHECK(bus.read_data(0x190U) == 0x20U);
        bus.write_data(0x1ABU, 0x01U); // USEREVSYSEVOUTC (present on 24-pin)
        CHECK(bus.read_data(0x1ABU) == 0x01U);
    }
}

TEST_CASE("tinyAVR 2-series ADC0 — 12-bit SAMPLE, 32-bit RESULT accumulation, and PGACTRL gain") {
    auto m = Machine::create_for_device("ATtiny1626");
    REQUIRE(m != nullptr);
    auto& bus = m->bus();

    // Configure VDD = 5.0 V reference, AIN1 positive input, enable ADC0
    bus.write_data(0x602U, 0x10U); // CTRLC: VREFSEL = VDD (5.0 V)
    bus.write_data(0x60CU, 0x01U); // MUXPOS: AIN1
    bus.write_data(0x600U, 0x01U); // CTRLA: ENABLE

    // 1. Single 12-bit conversion: 1.25 V / 5.0 V * 4096 = 1024 in both SAMPLE & RESULT
    m->analog_signal_bank().set_voltage(1, 1.25);
    bus.write_data(0x609U, 0x00U); // CTRLF: SAMPNUM = NONE (1 sample)
    bus.write_data(0x60BU, 0x00U); // PGACTRL: disabled (1x)
    bus.write_data(0x60AU, 0x11U); // COMMAND: MODE = SINGLE_12BIT | START
    bus.tick_peripherals(2000);
    const u16 sample1 = static_cast<u16>(bus.read_data(0x614U)) |
                        (static_cast<u16>(bus.read_data(0x615U)) << 8U);
    CHECK(sample1 >= 1018U);
    CHECK(sample1 <= 1030U);

    // 2. Series accumulation (CTRLF.SAMPNUM = ACC4 = 0x02) into 32-bit RESULT (0x610..0x613)
    bus.write_data(0x609U, 0x02U); // ACC4 (4 samples)
    bus.write_data(0x60AU, 0x21U); // COMMAND: MODE = SERIES | START
    bus.tick_peripherals(8000);
    const u32 result32 = static_cast<u32>(bus.read_data(0x610U)) |
                         (static_cast<u32>(bus.read_data(0x611U)) << 8U) |
                         (static_cast<u32>(bus.read_data(0x612U)) << 16U) |
                         (static_cast<u32>(bus.read_data(0x613U)) << 24U);
    CHECK(result32 >= 4080U);
    CHECK(result32 <= 4112U);

    // 3. PGACTRL 4x gain: 0.5 V * 4 = 2.0 V -> 2.0 / 5.0 * 4096 = 1638
    m->analog_signal_bank().set_voltage(1, 0.5);
    bus.write_data(0x609U, 0x00U); // SAMPNUM = NONE
    bus.write_data(0x60BU, static_cast<u8>((2U << 5U) | 0x01U)); // GAIN=4X (2), PGAEN=1
    bus.write_data(0x60AU, 0x11U); // MODE = SINGLE_12BIT | START
    bus.tick_peripherals(2000);
    const u16 sample_pga = static_cast<u16>(bus.read_data(0x614U)) |
                           (static_cast<u16>(bus.read_data(0x615U)) << 8U);
    CHECK(sample_pga >= 1628U);
    CHECK(sample_pga <= 1648U);

    // 4. Signed 12-bit differential mode (COMMAND.DIFF = 0x80): AIN1 (2.0 V) - AIN2 (0.75 V) = 1.25 V -> 512
    m->analog_signal_bank().set_voltage(1, 2.0);
    m->analog_signal_bank().set_voltage(2, 0.75);
    bus.write_data(0x60BU, 0x00U); // PGA off
    bus.write_data(0x60DU, 0x02U); // MUXNEG: AIN2
    bus.write_data(0x60AU, 0x91U); // DIFF (0x80) | SINGLE_12BIT (0x10) | START (0x01)
    bus.tick_peripherals(2000);
    const u16 sample_diff = static_cast<u16>(bus.read_data(0x614U)) |
                            (static_cast<u16>(bus.read_data(0x615U)) << 8U);
    CHECK(sample_diff >= 506U);
    CHECK(sample_diff <= 518U);
}

TEST_CASE("tinyAVR 2-series header fixes: SP, PORT, USART, CCL, and ADC0 STATUS") {
    using namespace vioavr::core::devices;

    // ATtiny1626 (20-pin)
    CHECK(attiny1626.spl_address == 0x3DU);
    CHECK(attiny1626.sph_address == 0x3EU);
    CHECK(attiny1626.ports[0].pin_ctrl_base == 0x410U);
    CHECK(attiny1626.ports[0].vector_index == 6U);
    CHECK(attiny1626.ports[1].pin_ctrl_base == 0x430U);
    CHECK(attiny1626.ports[1].vector_index == 7U);
    CHECK(attiny1626.ports[2].pin_ctrl_base == 0x450U);
    CHECK(attiny1626.ports[2].vector_index == 24U);
    CHECK(attiny1626.uarts8x[0].txd_pin_address == 0x424U);
    CHECK(attiny1626.uarts8x[0].txd_pin_bit == 2U);
    CHECK(attiny1626.uarts8x[0].rxd_pin_address == 0x424U);
    CHECK(attiny1626.uarts8x[0].rxd_pin_bit == 3U);
    CHECK(attiny1626.uarts8x[1].txd_pin_address == 0x404U);
    CHECK(attiny1626.uarts8x[1].txd_pin_bit == 1U);
    CHECK(attiny1626.uarts8x[1].rxd_pin_address == 0x404U);
    CHECK(attiny1626.uarts8x[1].rxd_pin_bit == 2U);
    CHECK(attiny1626.ccl.luts[0].output_pin_address == 0x404U);
    CHECK(attiny1626.ccl.luts[0].output_bit_index == 4U);
    CHECK(attiny1626.ccl.luts[1].output_pin_address == 0x404U);
    CHECK(attiny1626.ccl.luts[1].output_bit_index == 7U);
    CHECK(attiny1626.ccl.luts[2].output_pin_address == 0x424U);
    CHECK(attiny1626.ccl.luts[2].output_bit_index == 3U);
    CHECK(attiny1626.ccl.luts[3].output_pin_address == 0x404U);
    CHECK(attiny1626.ccl.luts[3].output_bit_index == 5U);
    CHECK(attiny1626.adcs8x[0].status_address == 0x606U);
    CHECK(attiny1626.adcs8x[0].wcomp_vector_index == 21U);

    // ATtiny424 (14-pin): USART1 default stays PA1/PA2, LUT3 stays PA5
    CHECK(attiny424.uarts8x[0].txd_pin_address == 0x424U);
    CHECK(attiny424.uarts8x[1].txd_pin_address == 0x404U);
    CHECK(attiny424.ccl.luts[3].output_pin_address == 0x404U);
    CHECK(attiny424.ccl.luts[3].output_bit_index == 5U);

    // ATtiny1627 (24-pin): LUT3 defaults to PC4
    CHECK(attiny1627.ccl.luts[3].output_pin_address == 0x444U);
    CHECK(attiny1627.ccl.luts[3].output_bit_index == 4U);
}

TEST_CASE("ATtiny1626 ADC0 tinyAVR 2-series bitfields match ATDF") {
    auto m = Machine::create_for_device("ATtiny1626");
    REQUIRE(m != nullptr);
    auto& bus = m->bus();
    m->analog_signal_bank().set_voltage(1, 1.024);
    m->analog_signal_bank().set_voltage(2, 2.274);

    // Enable ADC0, CTRLB.PRESC = 0x00 (DIV2), CTRLC.REFSEL = 0x05 (2.048 V)
    bus.write_data(0x600U, 0x01U); // CTRLA: ENABLE
    bus.write_data(0x601U, 0x00U); // CTRLB: PRESC = DIV2
    bus.write_data(0x602U, 0x05U); // CTRLC: REFSEL = 2.048 V
    bus.write_data(0x608U, 0x04U); // CTRLE: SAMPDUR = 4
    bus.write_data(0x60CU, 0x01U); // MUXPOS: AIN1

    // 1. REFSEL 2.048 V: 1.024 V -> 2048 (mid-scale 12-bit)
    bus.write_data(0x605U, 0x3FU); // clear INTFLAGS
    bus.write_data(0x60AU, 0x11U); // SINGLE_12BIT | IMMEDIATE
    bus.tick_peripherals(200);
    const u16 s_ref = static_cast<u16>(bus.read_data(0x614U)) |
                      (static_cast<u16>(bus.read_data(0x615U)) << 8U);
    CHECK(s_ref >= 2040U);
    CHECK(s_ref <= 2056U);
    // INTFLAGS: RESRDY (bit 0) and SAMPRDY (bit 1) set
    const u8 flags = bus.read_data(0x605U);
    CHECK((flags & 0x01U) != 0U);
    CHECK((flags & 0x02U) != 0U);

    // 2. CTRLD.WINCM = ABOVE (0x02), WINSRC = SAMPLE (bit 3) -> WCMP is bit 2 (0x04)
    bus.write_data(0x605U, 0x3FU);
    bus.write_data(0x61EU, 0xE8U); // WINHT = 1000 (0x03E8)
    bus.write_data(0x61FU, 0x03U);
    bus.write_data(0x603U, 0x0AU); // CTRLD: WINSRC=SAMPLE | WINCM=ABOVE
    bus.write_data(0x60AU, 0x11U); // SINGLE_12BIT | IMMEDIATE
    bus.tick_peripherals(200);
    CHECK((bus.read_data(0x605U) & 0x04U) != 0U);

    // 3. Negative signed differential: AIN1 (1.024) - AIN2 (2.274) = -1.25 V @ 5.0 V ref -> -512
    bus.write_data(0x602U, 0x00U); // VDD = 5.0 V
    bus.write_data(0x603U, 0x00U); // WINCM off
    bus.write_data(0x605U, 0x3FU);
    bus.write_data(0x60DU, 0x02U); // MUXNEG: AIN2
    bus.write_data(0x60AU, 0x91U); // DIFF | SINGLE_12BIT | IMMEDIATE
    bus.tick_peripherals(200);
    const auto s_neg = static_cast<int16_t>(
        static_cast<u16>(bus.read_data(0x614U)) |
        (static_cast<u16>(bus.read_data(0x615U)) << 8U));
    CHECK(s_neg <= -506);
    CHECK(s_neg >= -518);

    // 4. STATUS (0x606) ADCBUSY clears after conversion; MUXPOS_WRITE trigger works
    bus.write_data(0x605U, 0x3FU);
    bus.write_data(0x60AU, 0x12U); // SINGLE_12BIT | MUXPOS_WRITE (0x02)
    bus.write_data(0x60CU, 0x01U); // trigger by writing MUXPOS
    CHECK((bus.read_data(0x606U) & 0x01U) != 0U); // busy right after trigger
    bus.tick_peripherals(200);
    CHECK((bus.read_data(0x606U) & 0x01U) == 0U); // idle after completion
    CHECK((bus.read_data(0x605U) & 0x01U) != 0U); // RESRDY set
}

TEST_CASE("tinyAVR 0/1-series header fixes: CPU.SPH, PORTMUX CTRLB, and TCA0 WO pins") {
    using namespace vioavr::core::devices;

    // 8-pin tinyAVR 0/1-series: WO0=PA3, WO1..3=PA1..PA3
    CHECK(attiny412.sph_address == 0x3EU);
    CHECK(attiny412.portmux.twispiroutea_address == 0x201U);
    CHECK(attiny412.portmux.tca_wo_pin_bit[0] == 3U);
    CHECK(attiny412.portmux.tca_wo_pin_bit[1] == 1U);
    CHECK(attiny412.portmux.tca_wo_pin_bit[2] == 2U);
    CHECK(attiny412.portmux.tca_wo_pin_bit[3] == 3U);

    // 20-pin tinyAVR 0/1-series: WO0..5=0..5
    CHECK(attiny1616.sph_address == 0x3EU);
    CHECK(attiny1616.portmux.twispiroutea_address == 0x201U);
    CHECK(attiny1616.portmux.tca_wo_pin_bit[0] == 0U);
    CHECK(attiny1616.portmux.tca_wo_pin_bit[1] == 1U);
    CHECK(attiny1616.portmux.tca_wo_pin_bit[2] == 2U);
    CHECK(attiny1616.portmux.tca_wo_pin_bit[3] == 3U);
    CHECK(attiny1616.portmux.tca_wo_pin_bit[4] == 4U);
    CHECK(attiny1616.portmux.tca_wo_pin_bit[5] == 5U);

    // ATDF-verified PORTB_PORT vector (4) and PIN0CTRL base (0x430) on ATtiny406
    CHECK(attiny406.ports[1].vector_index == 4U);
    CHECK(attiny406.ports[1].pin_ctrl_base == 0x430U);
}

TEST_CASE("classic ATtiny header fixes: vectors, AVR8L ports, ACSRA, UART1, and Timer0/1") {
    using namespace vioavr::core::devices;

    // 16 KB flash devices use 4-byte interrupt vectors
    CHECK(attiny1634.interrupt_vector_size == 4U);
    CHECK(attiny167.interrupt_vector_size == 4U);

    // AVR8L PORTB/PORTA base addresses (no +0x20 bias)
    CHECK(attiny10.ports[0].pin_address == 0x00U);
    CHECK(attiny10.ports[0].ddr_address == 0x01U);
    CHECK(attiny10.ports[0].port_address == 0x02U);
    CHECK(attiny40.ports[0].pin_address == 0x04U); // PORTB
    CHECK(attiny40.ports[1].pin_address == 0x1BU); // PORTC
    CHECK(attiny40.ports[2].pin_address == 0x00U); // PORTA

    // ACSRA addresses
    CHECK(attiny861.acs[0].acsr_address == 0x28U);
    CHECK(attiny1634.acs[0].acsr_address == 0x26U);
    CHECK(attiny828.acs[0].acsr_address == 0x50U);
    CHECK(attiny20.acs[0].acsr_address == 0x14U);
    CHECK(attiny15.acs[0].acsr_address == 0x28U);

    // ATtiny441/841 UART1 addresses
    CHECK(attiny841.uarts[1].udr_address == 0x90U);
    CHECK(attiny841.uarts[1].ucsra_address == 0x96U);
    CHECK(attiny841.uarts[1].ucsrb_address == 0x95U);
    CHECK(attiny841.uarts[1].ucsrc_address == 0x94U);

    // Timer0/1 addresses and TIMSK masks
    CHECK(attiny85.timers8[0].compare_b_enable_mask == 0x08U);
    CHECK(attiny861.timers8[0].tcnt_address == 0x52U);
    CHECK(attiny15.adcs[0].admux_address == 0x27U);
    CHECK(attiny15.timers16[0].tcnt_address == 0x4FU);
    CHECK(attiny13a.timers8[0].overflow_enable_mask == 0x02U);
    CHECK(attiny13a.timers8[0].compare_a_enable_mask == 0x04U);
    CHECK(attiny13a.timers8[0].compare_b_enable_mask == 0x08U);
}

TEST_CASE("tinyAVR 0/1-series EVSYS split ASYNC/SYNC, DAC0/1/2, SYSCFG.REVID, and classic ATtiny closures") {
    using namespace vioavr::core::devices;

    // 1. tinyAVR 0/1-series split ASYNC/SYNC EVSYS + ADC0/ADC1 user events
    {
        auto m = Machine::create_for_device("ATtiny412");
        REQUIRE(m != nullptr);
        auto& bus = m->bus();
        bus.write_data(0x181U, 0x03U); // SYNCSTROBE
        bus.write_data(0x18AU, 0x05U); // SYNCCH0
        bus.write_data(0x1A2U, 0x01U); // SYNCUSER0
        CHECK(bus.read_data(0x181U) == 0x03U);
        CHECK(bus.read_data(0x18AU) == 0x05U);
        CHECK(bus.read_data(0x1A2U) == 0x01U);
        CHECK(attiny412.adcs8x[0].user_event_address == 0x193U);
        CHECK(attiny412.syscfg.revid_address == 0xF01U);
    }

    // 2. tinyAVR 1-series DAC0 (ATtiny412) and DAC0/1/2 (ATtiny3217)
    CHECK(attiny412.dac8x_count == 1U);
    CHECK(attiny412.dacs8x[0].ctrla_address == 0x680U);
    CHECK(attiny412.dacs8x[0].data_address == 0x681U);
    {
        auto m = Machine::create_for_device("ATtiny412");
        REQUIRE(m != nullptr);
        auto& bus = m->bus();
        bus.write_data(0x680U, 0x41U); // DAC0 CTRLA: OUTEN | ENABLE
        bus.write_data(0x681U, 0x80U); // mid-scale
        bus.tick_peripherals(4);
        CHECK(bus.read_data(0x680U) == 0x41U);
        CHECK(bus.read_data(0x681U) == 0x80U);
        const double vout = m->analog_signal_bank().voltage(64);
        CHECK(vout > 0.0);
    }
    CHECK(attiny3217.dac8x_count == 3U);
    CHECK(attiny3217.dacs8x[0].ctrla_address == 0x6A0U);
    CHECK(attiny3217.dacs8x[1].ctrla_address == 0x6A8U);
    CHECK(attiny3217.dacs8x[2].ctrla_address == 0x6B0U);

    // 3. Classic ATtiny SPL/SPH, 8-bit HS Timer1 guard, and ADMUXB
    CHECK(attiny13a.sph_address == 0x00U);
    CHECK(attiny11.spl_address == 0x00U);
    CHECK(attiny11.sph_address == 0x00U);
    CHECK(attiny85.timers16[0].is_8bit_timer1 == true);
    CHECK(attiny441.adcs[0].admuxb_address == 0x28U);
    CHECK(attiny841.adcs[0].admuxb_address == 0x28U);
    CHECK(attiny828.adcs[0].admuxb_address == 0x7DU);
    {
        auto m = Machine::create_for_device("ATtiny841");
        REQUIRE(m != nullptr);
        auto& bus = m->bus();
        bus.write_data(0x28U, 0xA5U); // ADMUXB
        CHECK(bus.read_data(0x28U) == 0xA5U);
    }
}
