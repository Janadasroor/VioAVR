#include "doctest.h"
#include "vioavr/core/adc.hpp"
#include "vioavr/core/adc10b.hpp"
#include "vioavr/core/adc8x.hpp"
#include "vioavr/core/pin_map.hpp"
#include "vioavr/core/tc.hpp"
#include "vioavr/core/adcea.hpp"
#include "vioavr/core/analog_signal_bank.hpp"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/awex.hpp"
#include "vioavr/core/dac.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/eusart.hpp"
#include "vioavr/core/gpio_port.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/tcd.hpp"
#include "vioavr/core/tce.hpp"
#include "vioavr/core/timer16.hpp"
#include "vioavr/core/timer8.hpp"
#include "vioavr/core/twi8x.hpp"
#include "vioavr/core/usi.hpp"
#include "vioavr/core/viospice.hpp"
#include "vioavr/core/vref.hpp"
#include <array>
#include <cmath>

using namespace vioavr::core;

// ============================================================================
// Track 1: CPU & JIT Core P0s
// ============================================================================

TEST_CASE("Audit P0 [T1-BUG6]: AVR8L unsupported opcode advances PC in run()") {
    const auto* dev = DeviceCatalog::find("ATtiny10");
    REQUIRE(dev != nullptr);
    MemoryBus bus{*dev};
    AvrCpu cpu{bus};
    cpu.reset();
    const std::array<u16, 2> prog{0x9C00U, 0x0000U}; // MUL (unsupported on AVR8L), NOP
    bus.load_flash(prog);
    cpu.run(10);
    CHECK(cpu.program_counter() >= 1U);
}

// ============================================================================
// Track 2: Classic Timers & PWM P0s
// ============================================================================

TEST_CASE("Audit P0 [T2-BUG1]: Timer16 OCR1B match does not toggle OC1A") {
    const auto* dev = DeviceCatalog::find("ATmega328P");
    REQUIRE(dev != nullptr);
    MemoryBus bus{*dev};
    PinMux pm{10};
    Timer16 timer1{"TIMER1", dev->timers16[0], &pm};
    timer1.set_bus(bus);
    bus.attach_peripheral(timer1);

    GpioPort portb{"PORTB", 0x23, 0x24, 0x25, pm};
    bus.attach_peripheral(portb);
    timer1.connect_compare_output_a(portb, 1);
    timer1.connect_compare_output_b(portb, 2);
    portb.write(0x24, 0x06); // PB1, PB2 outputs

    // CTC mode (WGM12=1), COM1A=1 (toggle on A), COM1B=1 (toggle on B), CS10=1
    const auto& d = dev->timers16[0];
    bus.write_data(d.ocra_address + 1, 0);
    bus.write_data(d.ocra_address, 10);
    bus.write_data(d.ocrb_address + 1, 0);
    bus.write_data(d.ocrb_address, 5);
    bus.write_data(d.tccra_address, 0x50U); // COM1A0=1, COM1B0=1
    bus.write_data(d.tccrb_address, 0x09U); // WGM12=1, CS10=1

    const u8 oc1a_before = (portb.read(0x23) >> 1) & 0x01U;
    timer1.tick(6); // crosses OCR1B=5, before OCR1A=10
    const u8 oc1a_after_b = (portb.read(0x23) >> 1) & 0x01U;
    CHECK(oc1a_after_b == oc1a_before);
}

TEST_CASE("Audit P0 [T2-BUG2]: Timer8 Fast PWM OCR0A=0 non-inverting is not stuck 100% HIGH") {
    const auto* dev = DeviceCatalog::find("ATmega328P");
    REQUIRE(dev != nullptr);
    MemoryBus bus{*dev};
    PinMux pm{10};
    Timer8 timer0{"TIMER0", dev->timers8[0], &pm};
    timer0.set_bus(bus);
    bus.attach_peripheral(timer0);

    GpioPort portd{"PORTD", 0x29, 0x2A, 0x2B, pm};
    bus.attach_peripheral(portd);
    timer0.connect_compare_output_a(portd, 6);
    portd.write(0x2A, 0x40); // PD6 output

    const auto& d = dev->timers8[0];
    bus.write_data(d.ocra_address, 0x00U);
    bus.write_data(d.tccra_address, 0x83U); // COM0A=2 (non-inverting), WGM=3 (Fast PWM)
    bus.write_data(d.tccrb_address, 0x01U); // CS=1

    // Run 2 full periods (512 cycles) and count HIGH ticks
    int high_ticks = 0;
    for (int i = 0; i < 512; ++i) {
        timer0.tick(1);
        if ((portd.read(0x29) >> 6) & 0x01U) {
            ++high_ticks;
        }
    }
    // Datasheet: 1-clock narrow spike per 256 clocks (<= 4 ticks out of 512), NEVER stuck HIGH (512)
    CHECK(high_ticks < 20);
}

TEST_CASE("Audit P0 [T2-BUG3]: Awex inserts rising high-side dead-time (DTHS)") {
    AwexDescriptor desc{};
    desc.ctrl_address = 0x0880;
    desc.dtboth_address = 0x0886;
    desc.dtls_address = 0x0888;
    desc.dths_address = 0x0889;
    desc.outoven_address = 0x088C;

    Awex awex{"AWEXC", desc};
    awex.reset();
    awex.write(desc.ctrl_address, 0x01U);   // DTI CCAEN
    awex.write(desc.dths_address, 10U);     // 10 cycles high-side dead-time
    awex.set_wo_level(0, false);
    awex.tick(20);
    awex.set_wo_level(0, true);             // Rising edge -> must hold DH LOW during dead-time
    awex.tick(1);
    CHECK(awex.get_dh_level(0) == false);
    awex.tick(15);
    CHECK(awex.get_dh_level(0) == true);
}

// ============================================================================
// Track 3: Modern Timers & CCL P0s
// ============================================================================

TEST_CASE("Audit P0 [T3-TCD01]: Tcd STATUS.ENRDY and STATUS.CMDRDY are set after reset") {
    const auto* dev = DeviceCatalog::find("AVR128DA48");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->tcd_count > 0);
    Tcd tcd{dev->timers_tcd[0]};
    tcd.reset();
    const u8 status = tcd.read(dev->timers_tcd[0].status_address);
    CHECK((status & 0x01U) != 0U); // ENRDY
    CHECK((status & 0x02U) != 0U); // CMDRDY
}

TEST_CASE("Audit P0 [T3-TCE01]: Tce CTRLESET/CTRLECLR bit layout (DIR=bit0, LUPD=bit1, CMD=bits3:2)") {
    const auto* dev = DeviceCatalog::find("AVR16EB32");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->tce_count > 0);
    Tce tce{"TCE0", dev->timers_tce[0]};
    tce.reset();
    const auto& d = dev->timers_tce[0];
    tce.write(d.ctrleset_address, 0x02U); // LUPD = bit 1
    CHECK((tce.read(d.ctrleset_address) & 0x02U) == 0x02U);
    tce.write(d.ctrleclr_address, 0x02U);
    CHECK((tce.read(d.ctrleset_address) & 0x02U) == 0x00U);
}

// ============================================================================
// Track 4: Analog Peripherals P0s
// ============================================================================

TEST_CASE("Audit P0 [T4-BUG1]: AdcEa differential conversion returns signed two's complement (0 at Vpos==Vneg)") {
    const auto* dev = DeviceCatalog::find("AVR64EA48");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->adcea_count > 0);
    const auto& d = dev->adceas[0];
    AdcEa adc{d};
    AnalogSignalBank bank;
    bank.set_voltage(0, 1.5);
    bank.set_voltage(1, 1.5);
    adc.set_analog_signal_bank(&bank);
    adc.reset();

    adc.write(d.ctrla_address, 0x01U);               // ENABLE
    adc.write(d.ctrlc_address, 0x06U);               // 4.096V ref
    adc.write(d.muxpos_address, 0x00U);
    adc.write(d.muxneg_address, 0x01U);
    adc.write(d.command_address, 0x80U | 0x20U | 0x01U); // DIFF | 12-bit | START
    adc.tick(10000);

    const i16 res = static_cast<i16>(
        static_cast<u16>(adc.read(d.result_address)) |
        (static_cast<u16>(adc.read(d.result_address + 1)) << 8U));
    CHECK(res == 0);
}

TEST_CASE("Audit P0 [T4-BUG2]: AdcEa RESRDY clears on RESULT read and does NOT auto-clear on ISR entry") {
    const auto* dev = DeviceCatalog::find("AVR64EA48");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->adcea_count > 0);
    const auto& d = dev->adceas[0];
    AdcEa adc{d};
    AnalogSignalBank bank;
    bank.set_voltage(0, 1.0);
    adc.set_analog_signal_bank(&bank);
    adc.reset();

    adc.write(d.ctrla_address, 0x01U);
    adc.write(d.intctrl_address, 0x01U); // RESRDY IE
    adc.write(d.command_address, 0x01U); // START
    for (int i = 0; i < 200; ++i) {
        adc.tick(1);
    }
    REQUIRE((adc.read(d.intflags_address) & 0x01U) != 0U);

    // ISR entry must NOT auto-clear RESRDY
    InterruptRequest req{};
    REQUIRE(adc.consume_interrupt_request(req));
    CHECK((adc.read(d.intflags_address) & 0x01U) != 0U);

    // Reading RESULT must clear RESRDY
    (void)adc.read(d.result_address);
    CHECK((adc.read(d.intflags_address) & 0x01U) == 0U);
}

TEST_CASE("Audit P0 [T4-BUG3]: Adc8x on AVR128DA48 does not treat CTRLC.TIMEBASE bits [5:4] as VDD ref") {
    const auto* dev = DeviceCatalog::find("AVR128DA48");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->adc8x_count > 0);
    const auto& d = dev->adcs8x[0];
    Adc8x adc{d};
    VRef vref{dev->vref};
    vref.reset();
    // Set VREF.ADC0REF to 2.048V (0x01 on AVR-Dx)
    vref.write(dev->vref.ctrla_address, 0x01U);

    AnalogSignalBank bank;
    bank.set_voltage(0, 1.024);
    adc.set_analog_signal_bank(&bank);
    adc.set_vdd(5.0);
    adc.set_vref_peripheral(&vref);
    adc.reset();

    adc.write(d.ctrla_address, 0x01U);   // ENABLE (12-bit)
    adc.write(d.ctrlc_address, 0x10U);   // TIMEBASE=16 (bits 5:4 == 0b01)
    adc.write(d.muxpos_address, 0x00U);
    adc.write(d.command_address, 0x01U); // STCONV
    adc.tick(10000);

    const u16 res = static_cast<u16>(adc.read(d.res_address)) |
                    (static_cast<u16>(adc.read(d.res_address + 1)) << 8U);
    CHECK(res >= 2000U);
    CHECK(res <= 2100U);
}

// ============================================================================
// Track 5: Serial Peripherals P0s
// ============================================================================

TEST_CASE("Audit P0 [T5-BUG1]: Usi USICS[1:0]=10 (0x08) accepts USICLK strobe per ATtiny85 Table 15-1") {
    const auto* dev = DeviceCatalog::find("ATtiny85");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->usi_count > 0);
    const auto& d = dev->usis[0];
    Usi usi{"USI", d};
    usi.reset();
    usi.write(d.usidr_address, 0xA5U);
    // ATtiny85 SPI master strobe: USIWM0 (0x10) | USICS1 (0x08) | USICLK (0x02)
    usi.write(d.usicr_address, 0x10U | 0x08U | 0x02U);
    CHECK((usi.read(d.usisr_address) & 0x0FU) == 1U);
}

TEST_CASE("Audit P0 [T5-BUG3]: Twi8x consume_interrupt_request() preserves WIF and CLKHOLD") {
    auto m = Machine::create_for_device("ATmega4809");
    REQUIRE(m != nullptr);
    const auto& d = m->bus().device().twis8x[0];
    auto* twi = dynamic_cast<Twi8x*>(m->bus().get_peripheral_by_name("TWI8X"));
    REQUIRE(twi != nullptr);
    twi->write(d.mctrla_address, 0x41U);  // WIEN | ENABLE
    twi->write(d.mstatus_address, 0x01U); // BUSSTATE = IDLE
    twi->write(d.maddr_address, 0x50U);   // SLA+W
    twi->tick(1000);
    InterruptRequest req{};
    REQUIRE(twi->consume_interrupt_request(req));
    CHECK((twi->read(d.mstatus_address) & 0x60U) == 0x60U);
}

// ============================================================================
// Track 6: Memory Bus & Interrupts P0s
// ============================================================================

TEST_CASE("Audit P0 [T6-BUG1]: Classic AVR MCUCR.IVSEL relocates interrupt vector table to boot_start_address") {
    auto m = Machine::create_for_device("ATmega328P");
    REQUIRE(m != nullptr);
    const u16 mcucr = m->bus().device().mcucr_address;
    REQUIRE(mcucr != 0U);
    m->bus().write_data(mcucr, 0x01U); // IVCE = 1
    m->bus().write_data(mcucr, 0x02U); // IVSEL = 1
    const u32 vec = m->cpu().interrupt_vector_word_address(1); // INT0
    CHECK(vec == m->bus().device().boot_start_address + 2U);
}

// ============================================================================
// Track 7: ATDF Pack & Device Descriptors P0s
// ============================================================================

TEST_CASE("Audit P0 [T7-BUG1]: Timer2 wgm0_mask matches ATDF TCCR2A.WGM2 (0x03) on ATmega328P/2560/168") {
    for (const char* name : {"ATmega328P", "ATmega2560", "ATmega168", "ATmega1280"}) {
        const auto* dev = DeviceCatalog::find(name);
        REQUIRE(dev != nullptr);
        REQUIRE(dev->timer8_count >= 2U);
        INFO("Device: " << name);
        CHECK(dev->timers8[1].wgm0_mask == 0x03U);
    }
}

TEST_CASE("Audit P0 [T7-BUG2/3]: ATtiny85 EXINT INT0 register addresses and PCINT0 descriptor match ATDF") {
    const auto* dev = DeviceCatalog::find("ATtiny85");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->ext_interrupt_count >= 1U);
    CHECK(dev->ext_interrupts[0].eicra_address == 0x55U); // MCUCR
    CHECK(dev->ext_interrupts[0].eimsk_address == 0x5BU); // GIMSK
    CHECK(dev->ext_interrupts[0].eifr_address == 0x5AU);  // GIFR

    REQUIRE(dev->pcint_count >= 1U);
    CHECK(dev->pcints[0].pcmsk_address == 0x35U);
    CHECK(dev->pcints[0].vector_index == 2U);
}

TEST_CASE("Audit P0 [T7-BUG4]: ADCSRB.MUX5 mask is 0x08 (not 0x20) on ATmega1280/640/1281/2561/ATtiny861") {
    for (const char* name : {"ATmega1280", "ATmega640", "ATmega1281", "ATmega2561", "ATtiny861"}) {
        const auto* dev = DeviceCatalog::find(name);
        REQUIRE(dev != nullptr);
        REQUIRE(dev->adc_count >= 1U);
        INFO("Device: " << name);
        CHECK(dev->adcs[0].mux5_mask == 0x08U);
    }
}

// ============================================================================
// Track 8: Cosim Analog Bridge / DAC Scaling P0
// ============================================================================

TEST_CASE("Audit P0 [T8-BUG2]: Classic Dac drives scaled Volts (not 0..1) on PinMux and VioSpice analog outputs") {
    const auto* dev = DeviceCatalog::find("AT90PWM316");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->dac_count >= 1U);
    VioSpice sim{*dev};
    sim.reset();
    const auto& d = dev->dacs[0];
    sim.set_operating_voltage(5.0);
    // Enable DAC (DAEN | DAOE) and write half-scale 512 (0x0200)
    sim.bus().write_data(d.dacon_address, d.daen_mask | d.dacoe_mask);
    sim.bus().write_data(d.dacl_address, 0x00U);
    sim.bus().write_data(d.dach_address, 0x02U);
    sim.bus().tick_peripherals(4);

    auto outs = sim.get_analog_outputs();
    REQUIRE(!outs.empty());
    CHECK(std::abs(outs[0] - 2.5) < 0.05);
}

// ============================================================================
// Remaining Unfixed P0 Regression Tests (Wave 2 Targets)
// ============================================================================

TEST_CASE("Audit P0 [T3-TC01]: XMEGA Tc CTRLFSET CMD=RESTART resets CNT (not CTRLE)") {
    TcDescriptor d{};
    d.ctrla_address = 0x0800;
    d.ctrlb_address = 0x0801;
    d.ctrle_address = 0x0804;
    d.ctrlfclr_address = 0x0808;
    d.ctrlfset_address = 0x0809;
    d.ctrlgclr_address = 0x080A;
    d.ctrlgset_address = 0x080B;
    d.cnt_address = 0x0820;
    d.period_address = 0x0826;

    Tc tc{"TCC0", d};
    tc.reset();
    tc.write(d.period_address, 0xFFU);
    tc.write(d.period_address + 1, 0x00U);
    tc.write(d.ctrla_address, 0x01U); // CLKSEL = DIV1
    tc.tick(10);
    REQUIRE(tc.read(d.cnt_address) == 10U);

    // XMEGA CTRLFSET CMD[1:0] = 0b10 (bits 3:2 -> 0x08) = RESTART must clear CNT to 0
    tc.write(d.ctrlfset_address, 0x08U);
    CHECK(tc.read(d.cnt_address) == 0U);
}

TEST_CASE("Audit P0 [T4-BUG2b]: Adc10b RESRDY clears on RESULT read and does NOT auto-clear on ISR entry") {
    const auto* dev = DeviceCatalog::find("AVR16DU14");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->adc10b_count > 0);
    const auto& d = dev->adcs10b[0];
    Adc10b adc{d};
    AnalogSignalBank bank;
    bank.set_voltage(0, 1.0);
    adc.set_analog_signal_bank(&bank);
    adc.reset();

    adc.write(d.ctrla_address, 0x01U);   // ENABLE
    adc.write(d.intctrl_address, 0x01U); // RESRDY IE
    adc.write(d.command_address, 0x01U); // START
    for (int i = 0; i < 200; ++i) {
        adc.tick(1);
    }
    REQUIRE((adc.read(d.intflags_address) & 0x01U) != 0U);

    // ISR entry must NOT auto-clear RESRDY
    InterruptRequest req{};
    REQUIRE(adc.consume_interrupt_request(req));
    CHECK((adc.read(d.intflags_address) & 0x01U) != 0U);

    // Reading RESULT must clear RESRDY
    (void)adc.read(d.result_address);
    CHECK((adc.read(d.intflags_address) & 0x01U) == 0U);
}

TEST_CASE("Audit P0 [T5-BUG2]: Eusart standard UART RX (BODR=0) receives 0x01 LSB-first (not 0x80)") {
    const auto* dev = DeviceCatalog::find("AT90PWM316");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->eusart_count > 0);
    const auto& d = dev->eusarts[0];
    VioSpice sim{*dev};
    sim.reset();

    auto* mux_ptr = sim.bus().pin_mux();
    REQUIRE(mux_ptr != nullptr);
    auto& mux = *mux_ptr;
    mux.claim_pin_by_address(d.rxd_pin_address, d.rxd_pin_bit, PinOwner::external);
    auto hold_rx = [&](bool high, int cycles) {
        mux.update_pin_by_address(d.rxd_pin_address, d.rxd_pin_bit, PinOwner::external, true, high);
        for (int k = 0; k < cycles; ++k) {
            sim.bus().tick_peripherals(1);
        }
    };

    // Idle HIGH before enabling EUSART RX
    hold_rx(true, 16);
    sim.bus().write_data(d.eucsra_address, 0x33U);     // 8-bit TX/RX
    sim.bus().write_data(d.mubrrl_address, 0x00U);     // 16 cycles/bit
    sim.bus().write_data(d.eucsrb_address, d.eus_en_mask); // EUS_EN=1, BODR=0 (LSB-first), EMCH=0

    // Standard UART frame for 0x01 (LSB-first): Idle(1), Start(0), b0=1, b1..b7=0, Stop(1)
    hold_rx(true, 16);
    hold_rx(false, 16); // start bit
    hold_rx(true, 16);  // bit 0 (LSB) = 1
    for (int i = 1; i < 8; ++i) {
        hold_rx(false, 16);
    }
    hold_rx(true, 32);  // stop bit

    const u8 rx = sim.bus().read_data(dev->uarts[0].udr_address);
    CHECK(rx == 0x01U);
}

TEST_CASE("Audit P0 [T8-BUG1]: Classic Adc with PinMap bound reads logical ADC0 from AnalogSignalBank[0]") {
    const auto* dev = DeviceCatalog::find("ATmega328P");
    REQUIRE(dev != nullptr);
    const auto& d = dev->adcs[0];
    MemoryBus bus{*dev};
    PinMux mux{10};
    Adc adc{"ADC", d, mux, 2U, 0x26U};
    adc.set_memory_bus(&bus);
    bus.attach_peripheral(adc);

    PinMap pm;
    pm.add_mapping("PORTC", 0x26U, 0U, 16U, "PC0"); // PC0 mapped to external_id 16
    AnalogSignalBank bank;
    bank.set_voltage(0, 2.5); // avr_adc_bridge(channel=0) writes slot 0
    adc.bind_pin_map(pm);
    adc.bind_signal_bank(bank);
    adc.reset();

    adc.write(d.admux_address, 0x40U);  // AVCC, channel 0
    adc.write(d.adcsra_address, 0xC0U); // ADEN | ADSC
    adc.tick(10000);
    const u16 res = static_cast<u16>(adc.read(d.adcl_address)) |
                    (static_cast<u16>(adc.read(d.adch_address)) << 8U);
    CHECK(res >= 500U);
    CHECK(res <= 525U);
}

TEST_CASE("Audit P0 [T8-BUG2b]: Dac8x on ATtiny412 is exposed via VioSpice::get_analog_outputs()") {
    const auto* dev = DeviceCatalog::find("ATtiny412");
    REQUIRE(dev != nullptr);
    REQUIRE(dev->dac8x_count > 0);
    VioSpice sim{*dev};
    sim.reset();
    const auto& d = dev->dacs8x[0];
    sim.set_operating_voltage(5.0);
    sim.bus().write_data(d.data_address, 0x80U);  // Half-scale (128/256)
    sim.bus().write_data(d.ctrla_address, 0x41U); // OUTEN | ENABLE
    sim.bus().tick_peripherals(4);

    auto outs = sim.get_analog_outputs();
    REQUIRE(!outs.empty());
    CHECK(outs[0] > 0.1);
}
