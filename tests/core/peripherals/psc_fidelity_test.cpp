#include "vioavr/core/devices/at90pwm316.hpp"
#include "doctest.h"
#include "vioavr/core/psc.hpp"
#include "vioavr/core/analog_comparator.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/pin_mux.hpp"
#include "vioavr/core/devices/at90pwm1.hpp"

namespace {
using namespace vioavr::core;
using namespace vioavr::core::devices;
}

TEST_CASE("PSC Fidelity - Basic PWM Cycle") {
    const auto& desc = at90pwm1.pscs[0];
    Psc psc {"PSC0", desc};
    psc.reset();
    
    // Period = 500 (OCR0RB)
    psc.write(desc.ocrrb_address + 1, 0x01);
    psc.write(desc.ocrrb_address, 0xF4);
    
    // Enable PSC (PRUN = 1)
    psc.write(desc.pctl_address, desc.prun_mask);
    
    psc.tick(500);
    CHECK((psc.read(desc.pifr_address) & desc.ec_flag_mask) != 0); 
}

TEST_CASE("PSC Fidelity - 12-bit Register Access (TEMP Buffer)") {
    const auto& desc = at90pwm1.pscs[0];
    Psc psc {"PSC0", desc};
    psc.reset();
    
    // Little-Endian: Write High first
    psc.write(desc.ocrsa_address + 1, 0x0A);
    CHECK(psc.read(desc.ocrsa_address + 1) == 0x00);
    
    psc.write(desc.ocrsa_address, 0xBC);
    CHECK(psc.read(desc.ocrsa_address + 1) == 0x0A);
    CHECK(psc.read(desc.ocrsa_address) == 0xBC);
}

TEST_CASE("PSC Fidelity - Interrupt Logic") {
    const auto& desc = at90pwm1.pscs[0];
    Psc psc {"PSC0", desc};
    psc.reset();
    
    // Period = 10
    psc.write(desc.ocrrb_address + 1, 0);
    psc.write(desc.ocrrb_address, 10);
    psc.write(desc.pctl_address, desc.prun_mask);
    psc.write(desc.pim_address, desc.ec_flag_mask);
    
    psc.tick(10);
    InterruptRequest req;
    CHECK(psc.pending_interrupt_request(req) == true);
    CHECK(req.vector_index == desc.ec_vector_index);
}

TEST_CASE("PSC Fidelity - Center Aligned Mode") {
    const auto& desc = at90pwm1.pscs[0];
    Psc psc {"PSC0", desc};
    psc.reset();
    
    // Period = 10
    psc.write(desc.ocrrb_address + 1, 0);
    psc.write(desc.ocrrb_address, 10);
    // Mode = 3 for Center Aligned (bits [4:3] = 11)
    psc.write(desc.pconf_address, 0x18); 
    psc.write(desc.pctl_address, desc.prun_mask); 
    
    psc.tick(10); // Up to 10
    CHECK((psc.read(desc.pifr_address) & desc.ec_flag_mask) == 0); 
    psc.tick(11); // Down to 0 + 1 cycle to set flag
    CHECK((psc.read(desc.pifr_address) & desc.ec_flag_mask) != 0);
}

TEST_CASE("PSC Fidelity - Analog Comparator Fault Protection") {
    const auto& psc_desc = at90pwm1.pscs[0];
    const auto& ac_desc = at90pwm1.acs[0];
    
    Psc psc {"PSC0", psc_desc};
    psc.reset();
    // Period = 100
    psc.write(psc_desc.ocrrb_address + 1, 0);
    psc.write(psc_desc.ocrrb_address, 100);
    psc.write(psc_desc.pctl_address, psc_desc.prun_mask); 
    
    psc.write(psc_desc.psoc_address, 0x05); // POEN0A, POEN0B
    psc.write(psc_desc.pfrc0a_address, 0x36); // PELEV=1 (Low), PFLTE=1 (Filter), PRFM=6 (Fault Level Auto)
    
    PinMux mux {3};
    MemoryBus bus {at90pwm1};
    AnalogComparator ac {"AC0", ac_desc, mux, 0};
    ac.reset();
    bus.attach_peripheral(ac);
    ac.connect_psc_fault(psc);
    bus.attach_peripheral(psc);
    
    ac.set_positive_input_voltage(0.8);
    ac.set_negative_input_voltage(0.5);
    bus.tick_peripherals(10); 
    
    ac.set_positive_input_voltage(0.3); // Diff = -0.2 -> Raw Output = 0 (FAULT if PELEV=1)
    bus.tick_peripherals(10); // AC propagates 0 to PSC
    
    bus.tick_peripherals(10); // PSC processes the fault through its filter
    
    CHECK((bus.read_data(psc_desc.pifr_address) & psc_desc.capt_flag_mask) != 0); 
}

TEST_CASE("PSC Fidelity - Output Polarity") {
    const auto& desc = at90pwm1.pscs[0];
    Psc psc {"PSC0", desc};
    psc.reset();
    
    psc.write(desc.psoc_address, 0x05); 
    psc.write(desc.ocrra_address + 1, 0);
    psc.write(desc.ocrra_address, 10);
    psc.write(desc.ocrrb_address + 1, 0);
    psc.write(desc.ocrrb_address, 10);
    psc.write(desc.pctl_address, desc.prun_mask); 
    
    CHECK(psc.read_output_a() == true);
    CHECK(psc.read_output_b() == true);
 
    psc.write(desc.pconf_address, 0x04); // Set POP0
    psc.tick(1);
    CHECK(psc.read_output_a() == false);
    CHECK(psc.read_output_b() == false);
}

TEST_CASE("PSC Fidelity - Burst Flank Modulation (PBFM)") {
    const auto& desc = at90pwm1.pscs[0];
    Psc psc {"PSC0", desc};
    psc.reset();
    
    // Period = 100
    psc.write(desc.ocrrb_address + 1, 0);
    psc.write(desc.ocrrb_address, 100);
    
    // First pulse: 10 to 30
    psc.write(desc.ocrsa_address + 1, 0);
    psc.write(desc.ocrsa_address, 10);
    psc.write(desc.ocrra_address + 1, 0);
    psc.write(desc.ocrra_address, 30);
    
    // Second pulse: 60 to 80
    psc.write(desc.ocrsb_address + 1, 0);
    psc.write(desc.ocrsb_address, 60);
    
    // Enable Output A in PSOC
    psc.write(desc.psoc_address, 0x01);
    
    // Enable PBFM (bit 1 of PCTL) and PRUN
    psc.write(desc.pctl_address, desc.prun_mask | desc.pbfm_mask);
    
    // Check initial state (counter=0, before first pulse)
    CHECK(psc.read_output_a() == false);
    
    // Tick to 15 (inside first pulse)
    psc.tick(15);
    CHECK(psc.read_output_a() == true);
    
    // Tick to 40 (between pulses)
    psc.tick(25);
    CHECK(psc.read_output_a() == false);
    
    // Tick to 70 (inside second pulse: 60 to 100)
    psc.tick(30);
    CHECK(psc.read_output_a() == true);
    
    // Tick to 99 (still inside second pulse)
    psc.tick(29);
    CHECK(psc.read_output_a() == true);

    // Tick to 100 -> wraps to 0 (after second pulse)
    psc.tick(1);
    CHECK(psc.read_output_a() == false);
}

TEST_CASE("PSC OCRn double-buffers while running and respects PLOCK")
{
    const auto& desc = devices::at90pwm316.pscs[0];
    Psc psc("PSC0", desc);
    psc.reset();

    // Stopped (PRUN=0): writes take effect immediately
    psc.write(desc.ocrsa_address + 1, 0);
    psc.write(desc.ocrsa_address, 0);
    psc.write(desc.ocrra_address + 1, 0);
    psc.write(desc.ocrra_address, 20);
    psc.write(desc.ocrrb_address + 1, 0);
    psc.write(desc.ocrrb_address, 100);
    psc.write(desc.psoc_address, desc.poena_mask);
    psc.write(desc.pconf_address, 0x00); // One-Ramp, PLOCK=0
    psc.write(desc.pctl_address, desc.prun_mask);

    // At counter=10, output A is high (0 <= 10 < 20)
    psc.tick(10);
    CHECK(psc.read_output_a() == true);

    // Mid-cycle write to OCR0RA = 60 while running must NOT affect current cycle
    psc.write(desc.ocrra_address + 1, 0);
    psc.write(desc.ocrra_address, 60);
    // Readback still returns the newly buffered value (60)
    CHECK(psc.read(desc.ocrra_address) == 60);

    // At counter=25, current cycle must STILL use active OCR0RA=20 (output LOW)
    psc.tick(15);
    CHECK(psc.read_output_a() == false);

    // Roll over end-of-cycle (100 total ticks -> counter=0), latching OCR0RA=60
    psc.tick(75);
    psc.tick(40); // counter=40: active OCR0RA is now 60 -> output HIGH
    CHECK(psc.read_output_a() == true);

    // With PLOCK (PCNFn bit 5 = 0x20) set, new buffered write holds past rollover
    psc.write(desc.pconf_address, 0x20);
    psc.write(desc.ocrra_address + 1, 0);
    psc.write(desc.ocrra_address, 10);
    psc.tick(60); // wrap to 0 with PLOCK=1
    psc.tick(30); // counter=30: still uses OCR0RA=60 -> output HIGH
    CHECK(psc.read_output_a() == true);

    // Clear PLOCK and roll over -> now OCR0RA=10 latches
    psc.write(desc.pconf_address, 0x00);
    psc.tick(70); // wrap to 0
    psc.tick(30); // counter=30 >= 10 -> output LOW
    CHECK(psc.read_output_a() == false);
}

TEST_CASE("PSC Fidelity - One-Ramp Phase-Shifted OUTB Wrap-Around") {
    const auto& desc = devices::at90pwm316.pscs[1];
    Psc psc("PSC1", desc);
    psc.reset();

    const u16 top = 1280;
    const u16 half = 640;
    const u16 dt = 10;

    auto write16 = [&](u16 addr, u16 val) {
        psc.write(addr + 1, static_cast<u8>((val >> 8) & 0xFF));
        psc.write(addr, static_cast<u8>(val & 0xFF));
    };

    write16(desc.ocrrb_address, top);
    psc.write(desc.psoc_address, desc.poena_mask | desc.poenb_mask);
    psc.write(desc.pconf_address, 0x00); // One-Ramp mode

    // Initial phase shift phi = 200
    u16 phi = 200;
    write16(desc.ocrsb_address, phi);
    write16(desc.ocrsa_address, phi + dt);
    write16(desc.ocrra_address, phi + half);
    psc.write(desc.pctl_address, desc.prun_mask);

    auto verify_cycle = [&](u16 expected_phi) {
        int a_high = 0, b_high = 0, overlap = 0;
        for (u16 c = 0; c < top; ++c) {
            bool a = psc.read_output_a();
            bool b = psc.read_output_b();
            bool exp_a = (c >= expected_phi + dt && c < expected_phi + half);
            u32 b_rise = static_cast<u32>(expected_phi) + half + dt;
            bool exp_b = (c < expected_phi) || (b_rise < top && c >= b_rise);
            CHECK(a == exp_a);
            CHECK(b == exp_b);
            if (a && b) ++overlap;
            if (a) ++a_high;
            if (b) ++b_high;
            psc.tick(1);
        }
        CHECK(overlap == 0);
        CHECK(a_high == half - dt);
        if (static_cast<u32>(expected_phi) + half + dt <= top) {
            CHECK(b_high == half - dt);
        }
    };

    verify_cycle(200);

    // Dynamic phase shift update while running: phi = 450 (latches at rollover)
    phi = 450;
    write16(desc.ocrsb_address, phi);
    write16(desc.ocrsa_address, phi + dt);
    write16(desc.ocrra_address, phi + half);
    // Roll through one cycle of old phi=200 to latch new values at end-of-cycle
    psc.tick(top);
    verify_cycle(450);

    // Boundary phi = 0 (non-wrapped)
    phi = 0;
    write16(desc.ocrsb_address, phi);
    write16(desc.ocrsa_address, phi + dt);
    write16(desc.ocrra_address, phi + half);
    psc.tick(top);
    verify_cycle(0);

    // Boundary phi = 640 (180 deg, OCRnRA == OCRnRB)
    phi = 640;
    write16(desc.ocrsb_address, phi);
    write16(desc.ocrsa_address, phi + dt);
    write16(desc.ocrra_address, phi + half);
    psc.tick(top);
    verify_cycle(640);
}
