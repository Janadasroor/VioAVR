#include "doctest.h"
#include "vioavr/core/amplifier.hpp"
#include "vioavr/core/awex.hpp"
#include "vioavr/core/cfd.hpp"
#include "vioavr/core/devices/atmega16m1.hpp"
#include "vioavr/core/devices/atmega32c1.hpp"
#include "vioavr/core/devices/atmega32m1.hpp"
#include "vioavr/core/devices/atmega64c1.hpp"
#include "vioavr/core/devices/atmega64hve2.hpp"
#include "vioavr/core/devices/atmega64m1.hpp"
#include "vioavr/core/devices/atmegas64m1.hpp"
#include "vioavr/core/devices/attiny167.hpp"
#include "vioavr/core/devices/attiny87.hpp"
#include "vioavr/core/devices/avr16eb14.hpp"
#include "vioavr/core/devices/avr16eb20.hpp"
#include "vioavr/core/devices/avr16eb28.hpp"
#include "vioavr/core/devices/avr16eb32.hpp"
#include "vioavr/core/devices/avr32eb14.hpp"
#include "vioavr/core/devices/avr32eb20.hpp"
#include "vioavr/core/devices/avr32eb28.hpp"
#include "vioavr/core/devices/avr32eb32.hpp"
#include "vioavr/core/lcd_controller.hpp"
#include "vioavr/core/mvio.hpp"
#include "vioavr/core/nvm_ctrl.hpp"
#include "vioavr/core/opamp.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/pll.hpp"
#include "vioavr/core/ptc.hpp"
#include "vioavr/core/sigrow.hpp"
#include "vioavr/core/timer10.hpp"
#include "vioavr/core/usb8x.hpp"
#include "vioavr/core/zcd.hpp"

#include <limits>
#include <string_view>

using namespace vioavr::core;

TEST_CASE("Wave U: LcdController clamps cycles_per_frame_, guards hz, syncs IRQ, and guards ranges") {
    PinMux pin_mux(4U);
    LcdDescriptor desc{};
    desc.lcdcra_address = 0xE4U;
    desc.lcdcrb_address = 0xE5U;
    desc.lcdfrr_address = 0xE6U;
    desc.lcdccr_address = 0xE7U;
    desc.lcddr_base_address = 0xECU;
    desc.lcddr_count = 0U; // Should not underflow range end
    desc.vector_index = 25U;

    LcdController lcd("LCD", desc, pin_mux);
    REQUIRE(lcd.mapped_ranges().size() == 1U);
    CHECK(lcd.mapped_ranges()[0].begin == 0xE4U);
    CHECK(lcd.mapped_ranges()[0].end == 0xE7U);

    // Non-positive and non-finite frequencies must be ignored (no SIGFPE on tick)
    lcd.set_frequency(0.0);
    lcd.set_frequency(-1000.0);
    lcd.set_frequency(std::numeric_limits<double>::quiet_NaN());
    lcd.set_frequency(std::numeric_limits<double>::infinity());

    // Very small positive frequency with async clock clamps cycles_per_frame_ to >= 1
    lcd.set_frequency(1.0);
    lcd.write(desc.lcdcrb_address, 0x80U); // LCDCS = async 32.768 kHz
    lcd.write(desc.lcdcra_address, 0x88U); // LCDEN | LCDIE
    lcd.tick(10);
    CHECK(lcd.interrupt_pending());
    InterruptRequest req{};
    CHECK(lcd.consume_interrupt_request(req));
    CHECK(req.vector_index == 25U);
    CHECK_FALSE(lcd.interrupt_pending());

    // Re-arm and verify reset clears interrupt_pending()
    lcd.tick(10);
    CHECK(lcd.interrupt_pending());
    lcd.reset();
    CHECK_FALSE(lcd.interrupt_pending());
}

TEST_CASE("Wave U: Usb8x min/max range, fifowp index, setup reset, and sticky W1C TRANS") {
    Usb8xDescriptor d{};
    d.ctrlb_address = 0x05C1U;
    d.ctrla_address = 0x05C2U; // Intentionally out-of-order to test min/max
    d.busstate_address = 0x05C3U;
    d.addr_address = 0x05C4U;
    d.fifowp_address = 0x05C5U;
    d.fiforp_address = 0x05C6U;
    d.epptr_address = 0x05C7U;
    d.intctrla_address = 0x05C9U;
    d.intctrlb_address = 0x05CAU;
    d.intflagsa_address = 0x05CBU;
    d.intflagsb_address = 0x05CCU;
    d.gen_vector_index = 40U;
    d.bus_vector_index = 41U;
    d.usb_pll_frequency_hz = 48000000ULL;

    Usb8x usb(d);
    auto ranges = usb.mapped_ranges();
    REQUIRE(ranges.size() == 1U);
    CHECK(ranges[0].begin == 0x05C1U);
    CHECK(ranges[0].end == 0x05CCU);

    // FIFOWP should store the write pointer, not the data byte
    usb.write(d.intctrlb_address, 0x02U); // TRANS IE
    usb.write(d.fifowp_address, 0xABU);
    CHECK(usb.read(d.fifowp_address) == 1U);
    CHECK(usb.interrupt_pending());

    // simulate_in_token must NOT clear sticky W1C INTFLAGSB.TRANS
    CHECK(usb.simulate_in_token(0));
    CHECK((usb.read(d.intflagsb_address) & 0x02U) != 0U);
    CHECK(usb.interrupt_pending());

    // W1C clears TRANS and interrupt_pending()
    usb.write(d.intflagsb_address, 0x02U);
    CHECK_FALSE(usb.interrupt_pending());

    // Reset clears pending interrupt from simulate_setup_packet
    usb.write(d.intctrlb_address, 0x04U); // SETUP IE
    Usb8x::SetupPacket setup{};
    setup.bmRequestType = 0x80U;
    setup.bRequest = 0x06U;
    setup.wLength = 18U;
    usb.simulate_setup_packet(setup);
    CHECK(usb.interrupt_pending());
    usb.reset();
    CHECK_FALSE(usb.interrupt_pending());

    // Optional unmapped addresses (0) must never match address 0
    CHECK(usb.read(0U) == 0U);
}

TEST_CASE("Wave U: Timer10 double-buffer PWM4A/PWM4B gating and consume vector guards") {
    Timer10Descriptor d{};
    d.tcnt_address = 0xBEU;
    d.tc4h_address = 0xBFU;
    d.ocra_address = 0xCFU;
    d.ocrb_address = 0xD0U;
    d.ocrc_address = 0xD1U;
    d.tccra_address = 0xC0U;
    d.tccrb_address = 0xC1U;
    d.timsk_address = 0x72U;
    d.tifr_address = 0x39U;
    d.cs_mask = 0x0FU;
    d.overflow_vector_index = 0U; // Disabled vector

    Timer10 t("T4", d);
    t.reset();
    t.write(d.tccrb_address, 0x01U); // Clock running
    t.write(d.tccra_address, 0x02U); // PWM4A=1, PWM4B=0
    t.write(d.ocrc_address, 100U);
    t.write(d.ocra_address, 10U);    // Buffered (PWM4A=1)
    t.write(d.ocrb_address, 20U);    // Immediate (PWM4B=0)
    CHECK(t.read(d.ocra_address) == 10U);
    CHECK(t.read(d.ocrb_address) == 20U);

    // consume_interrupt_request must ignore vector_index == 0 when descriptor vector is 0
    InterruptRequest req{};
    req.vector_index = 0U;
    CHECK_FALSE(t.consume_interrupt_request(req));
    // Unmapped optional register 0 must not match
    CHECK(t.read(0U) == 0U);
}

TEST_CASE("Wave U: Awex dtbothbuf_valid_ prevents stale overwrite on separate DTLSBUF/DTHSBUF writes") {
    AwexDescriptor d{};
    d.ctrl_address = 0x880U;
    d.status_address = 0x883U;
    d.dtboth_address = 0x884U;
    d.dtbothbuf_address = 0x885U;
    d.dtls_address = 0x886U;
    d.dths_address = 0x887U;
    d.dtlsbuf_address = 0x888U;
    d.dthsbuf_address = 0x889U;

    Awex awex("AWEX", d);
    awex.reset();
    awex.write(d.dtbothbuf_address, 0x11U);
    awex.on_update();
    CHECK(awex.read(d.dtboth_address) == 0x11U);

    // Now write DTLSBUF and DTHSBUF separately; dtboth_ must stay 0x11
    awex.write(d.dtlsbuf_address, 0x22U);
    awex.write(d.dthsbuf_address, 0x33U);
    awex.on_update();
    CHECK(awex.read(d.dtls_address) == 0x22U);
    CHECK(awex.read(d.dths_address) == 0x33U);
    CHECK(awex.read(d.dtboth_address) == 0x11U);
    CHECK(awex.read(0U) == 0U);
}

TEST_CASE("Wave U: PTC, ZCD, CFD, MVIO interrupt_pending sync and reset behavior") {
    // PTC: preserves auto-clear on consume while syncing base interrupt_pending()
    PtcDescriptor pd{};
    pd.base_address = 0x0130U;
    pd.eoc_vector_index = 37U;
    Ptc ptc(pd);
    ptc.write(0x0135U, 0x01U); // INTCTRL.EOC
    ptc.write(0x0130U, 0x01U); // ENABLE
    ptc.tick(2000);
    CHECK(ptc.interrupt_pending());
    InterruptRequest req{};
    CHECK(ptc.consume_interrupt_request(req));
    CHECK(req.vector_index == 37U);
    CHECK_FALSE(ptc.interrupt_pending());
    CHECK((ptc.read(0x0136U) & 0x01U) == 0U);
    // Out-of-bounds underflow guard
    CHECK(ptc.read(0x0010U) == 0U);

    // ZCD: AVR-Dx +2/+3 fallback offsets & interrupt_pending sync
    ZcdDescriptor zd{};
    zd.ctrla_address = 0x0680U;
    zd.vector_index = 15U;
    zd.pin_address = 0x0420U;
    zd.pin_bit = 1U;
    Zcd zcd(zd);
    zcd.write(0x0680U, 0x01U); // ENABLE
    zcd.write(0x0682U, 0x03U); // INTCTRL (offset +2) = BOTH
    CHECK(zcd.on_external_pin_change(0x0420U, 1U, PinLevel::high));
    CHECK(zcd.interrupt_pending());
    CHECK(zcd.consume_interrupt_request(req));
    CHECK_FALSE(zcd.interrupt_pending());

    // CFD: interrupt_pending sync in update_interrupt_pending/reset
    CfdDescriptor cd{};
    cd.xfdcsr_address = 0x00D0U;
    cd.vector_index = 18U;
    Cfd cfd(cd);
    cfd.write(0x00D3U, 0x02U); // INTCTRL
    cfd.write(0x00D0U, 0x01U); // ENABLE
    cfd.tick(2000);
    CHECK(cfd.interrupt_pending());
    cfd.reset();
    CHECK_FALSE(cfd.interrupt_pending());

    // MVIO: external VDDIO2 survives reset and consume clears interrupt_pending()
    MvioDescriptor md{};
    md.intctrl_address = 0x01A0U;
    md.intflags_address = 0x01A1U;
    md.status_address = 0x01A2U;
    md.vector_index = 12U;
    Mvio mvio(md);
    mvio.set_vddio2(3.3);
    mvio.write(0x01A0U, 0x02U);
    mvio.tick(1);
    CHECK(mvio.interrupt_pending());
    CHECK(mvio.consume_interrupt_request(req));
    CHECK_FALSE(mvio.interrupt_pending());
    mvio.reset();
    mvio.tick(1);
    CHECK((mvio.read(0x01A2U) & 0x01U) == 0x01U); // VDDIO2 still present after MCU reset
}

TEST_CASE("Wave U: Zero-address guards on Opamp, At90Amplifier, PllController, NvmCtrl, SigRow") {
    OpampDescriptor od{};
    Opamp opamp(od, 0U);
    CHECK(opamp.mapped_ranges().empty());
    CHECK(opamp.read(0U) == 0U);

    PinMux pm(4U);
    AmplifierDescriptor ad{};
    At90Amplifier amp("AMP", ad, pm);
    CHECK(amp.mapped_ranges().empty());
    CHECK(amp.read(0U) == 0U);

    PllController pll(0U);
    CHECK(pll.mapped_ranges().empty());
    CHECK(pll.read(0U) == 0U);

    NvmCtrlDescriptor nd{};
    NvmCtrl nvm(nd);
    CHECK(nvm.read(0U) == 0U);

    SigRowDescriptor sd{};
    sd.base_address = 0xFFF0U;
    sd.size = 0x40U;
    SigRow sig(sd);
    REQUIRE(sig.mapped_ranges().size() == 1U);
    CHECK(sig.mapped_ranges()[0].end == 0xFFFFU);
}

TEST_CASE("Wave U: All 8 AVR-EB descriptors wire WEX0 and all 9 LIN descriptors wire LIN") {
    const DeviceDescriptor* eb_parts[] = {
        &devices::avr16eb14, &devices::avr16eb20, &devices::avr16eb28, &devices::avr16eb32,
        &devices::avr32eb14, &devices::avr32eb20, &devices::avr32eb28, &devices::avr32eb32,
    };
    for (const auto* d : eb_parts) {
        CAPTURE(d->name);
        CHECK(d->wex_count == 1U);
        CHECK(d->wexs[0].ctrl_address == 0x0C80U);
    }

    struct LinExpect { const DeviceDescriptor* desc; u16 addr; u8 vec; };
    const LinExpect lin_parts[] = {
        {&devices::atmega16m1,   0xC8U, 20U},
        {&devices::atmega32c1,   0xC8U, 20U},
        {&devices::atmega32m1,   0xC8U, 20U},
        {&devices::atmega64c1,   0xC8U, 20U},
        {&devices::atmega64hve2, 0xC0U, 14U},
        {&devices::atmega64m1,   0xC8U, 20U},
        {&devices::atmegas64m1,  0xC8U, 20U},
        {&devices::attiny87,     0xC8U, 12U},
        {&devices::attiny167,    0xC8U, 12U},
    };
    for (const auto& exp : lin_parts) {
        CAPTURE(exp.desc->name);
        CHECK(exp.desc->lin_count == 1U);
        CHECK(exp.desc->lins[0].ctrla_address == exp.addr);
        CHECK(exp.desc->lins[0].vector_index == exp.vec);
        CHECK(exp.desc->lins[0].atmega_m1_layout);
    }
}
