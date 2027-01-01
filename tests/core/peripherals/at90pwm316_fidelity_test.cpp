#include "doctest.h"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/psc.hpp"
#include "vioavr/core/dac.hpp"
#include "vioavr/core/amplifier.hpp"
#include "vioavr/core/analog_comparator.hpp"
#include "vioavr/core/devices/at90pwm316.hpp"

using namespace vioavr::core;

TEST_CASE("AT90PWM316 - PSC Prescaler Timing") {
    auto machine = Machine::create_for_device("AT90PWM316");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    
    // PSC0 addresses for AT90PWM316
    const u16 pctl0 = 0xDB;
    const u16 pconf0 = 0xDA;
    const u16 ocrrb0 = 0xD8; // OCR0RB (TOP)
    
    // Set OCR0RB to 100
    bus.write_data(ocrrb0 + 1, 0);
    bus.write_data(ocrrb0, 100);
    
    // Enable PSC0, One-Ramp, Prescaler /32
    // PPRE = 10 (bits 7:6), PRUN = 1 (bit 0) -> 0x81
    bus.write_data(pctl0, 0x81);
    
    // PCNF0: One-Ramp (PMODE=00, bits 4:3)
    bus.write_data(pconf0, 0x00);
    
    // Run for 100 ticks (3200 cycles)
    for (int i = 0; i < 100; ++i) {
        bus.tick_peripherals(32);
    }
    
    // Check interrupt flags.
    const u16 pifr0 = 0xA0;
    CHECK((bus.read_data(pifr0) & 0x01) != 0);
}

TEST_CASE("AT90PWM316 DAC Fidelity") {
    auto machine = std::make_unique<Machine>(devices::at90pwm316);
    auto& bus = machine->bus();
    
    const u16 dacon = 0xAA;
    const u16 dacl = 0xAB;
    const u16 dach = 0xAC;
    
    // Enable DAC (DAEN=1, DACOE=1)
    bus.write_data(dacon, 0x03);
    
    // Write 512 (mid-range, ~2.5V or 0.5 normalized)
    // DAC update triggers on HIGH byte write (standard AVR ADC/DAC 10-bit pattern)
    bus.write_data(dacl, 0x00);
    bus.write_data(dach, 0x02); // 0x200 = 512
    
    // Verify peripheral internal state
    Dac* dac_ptr = nullptr;
    for (auto* p : bus.peripherals()) {
        if (auto* d = dynamic_cast<Dac*>(p)) {
            dac_ptr = d;
            break;
        }
    }
    REQUIRE(dac_ptr != nullptr);
    REQUIRE(dac_ptr->voltage() == doctest::Approx(512.0 / 1024.0));
    
    // Tick DAC to propagate to PinMux
    bus.tick_peripherals(1);
    
    auto state = bus.pin_mux()->get_state_by_address(0x23, 1); // PB1/DACOUT
    CHECK(state.owner == PinOwner::dac);
    CHECK(state.voltage == doctest::Approx(512.0 / 1024.0 * 5.0));
}

TEST_CASE("AT90PWM316 - EUSART Timing") {
    auto machine = std::make_unique<Machine>(devices::at90pwm316);
    auto& bus = machine->bus();
    
    const u16 ucsra = 0xC0; // shared status register
    const u16 eucsra = 0xC8;
    const u16 eucsrb = 0xC9;
    const u16 eudr = 0xCE;
    const u16 udr = 0xC6;
    const u16 mubrrl = 0xCC;
    
    // Enable EUSART (EUSART=1)
    bus.write_data(eucsrb, 0x10);
    // MUBRR = 0 (fastest) -> 16 cycles per bit
    bus.write_data(mubrrl, 0);
    
    // TX character: EUDR carries the high byte, UDR the low byte and
    // triggers transmission (datasheet 18.6.2).
    bus.write_data(eudr, 0x00);
    bus.write_data(udr, 0x55);
    
    // TX Complete lives in the shared UCSRA (bit 6).
    CHECK((bus.read_data(ucsra) & 0x40) == 0);
    
    // Run for 160 cycles (10 bits * 16 cycles)
    bus.tick_peripherals(160);
    
    // Check TX Complete is now set
    CHECK((bus.read_data(ucsra) & 0x40) != 0);
}

TEST_CASE("AT90PWM316 - EUSART Manchester Encoding") {
    auto machine = std::make_unique<Machine>(devices::at90pwm316);
    auto& bus = machine->bus();
    
    const u16 ucsra = 0xC0; // shared status register
    const u16 eucsra = 0xC8;
    const u16 eucsrb = 0xC9;
    const u16 eudr = 0xCE;
    const u16 udr = 0xC6;
    const u16 mubrrl = 0xCC;
    
    // Enable EUSART, Manchester mode, LSB first
    // EUSART (bit 4) = 1, EMCH (bit 1) = 1 -> 0x12
    bus.write_data(eucsrb, 0x12);
    // MUBRR = 0 -> 16 cycles per bit (8 cycles per half)
    bus.write_data(mubrrl, 0);
    
    // Write 0x01 (LSB is 1): EUDR high byte, UDR low byte triggers TX
    bus.write_data(eudr, 0x00);
    bus.write_data(udr, 0x01);
    
    // Tick 4 cycles
    bus.tick_peripherals(4);
    
    // Check TXD pin (PD0 for AT90PWM316 EUSART)
    // For '1', first half should be LOW (0), second half HIGH (1)
    auto state = bus.pin_mux()->get_state_by_address(0x29, 0); // PIND0
    CHECK(state.drive_level == false);
    
    // Tick another 8 cycles (total 12, now in second half of first bit)
    bus.tick_peripherals(8);
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true);
    
    // Write 0x00 (all bits 0)
    bus.write_data(eudr, 0x00);
    bus.tick_peripherals(16); // Finish first byte
    
    // Now start 0x00 (LSB 0)
    // For '0', first half should be HIGH (1), second half LOW (0)
    bus.tick_peripherals(4);
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true);
}

TEST_CASE("AT90PWM316 - PSC Complete Cycle (PCCYC)") {
    auto machine = Machine::create_for_device("AT90PWM316");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    
    const u16 pctl0 = 0xDB;
    const u16 ocrrb0 = 0xD8;
    
    bus.write_data(ocrrb0 + 1, 0);      // High byte first
    bus.write_data(ocrrb0, 10); // Low byte second (triggers update)
    
    // Enable PSC0, One-Ramp, Prescaler /1, PCCYC = 1
    // PCCYC is bit 1. PRUN is bit 0. -> 0x03
    bus.write_data(pctl0, 0x03);
    
    // Check it's running
    CHECK((bus.read_data(pctl0) & 0x01) != 0);
    
    // Run for 12 ticks (just over one cycle)
    bus.tick_peripherals(12);
    
    // Check PRUN is now CLEARED
    CHECK((bus.read_data(pctl0) & 0x01) == 0);
}

TEST_CASE("AT90PWM316 - PSC Fault Protection") {
    auto machine = Machine::create_for_device("AT90PWM316");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    
    // Configure PSC0: One-Ramp, PRUN=1, PSOC0: POEN0A=1
    // Configure PSC0: One-Ramp, PRUN=1, PSOC0: POEN0A=1, POEN0B=1
    bus.write_data(0xD0, 0x05); // PSOC0 = 5 (POEN0A=1, POEN0B=1)
    bus.write_data(0xDB, 0x01); // PCTL0 = 1 (PRUN=1)
    
    // Initially, pin PD0 should be driven by PSC
    // (Wait, we need to tick once to claim)
    bus.tick_peripherals(1);
    auto state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.owner == PinOwner::psc);
    
    // Set non-zero duty cycle so we can see it go LOW on fault
    bus.write_data(0xD9, 0); bus.write_data(0xD8, 100); // TOP=100
    bus.write_data(0xD3, 0); bus.write_data(0xD2, 0);   // SA=0
    bus.write_data(0xD5, 0); bus.write_data(0xD4, 50);  // RA=50
    
    // Set PSC0 Fault Mode: Fault on Level (Mode 6), No Filter
    bus.write_data(0xDC, 0x06); // PFRC0A = 6 (PELEV=0, trigger on LOW)
    
    // Trigger Fault (LOW level)
    for (auto* p : bus.peripherals()) {
        if (auto* psc = dynamic_cast<Psc*>(p)) {
            if (psc->name() == "PSC0" || psc->name() == "PSC") {
                psc->notify_fault(false, 0); // Fault A = false (triggered)
            }
        }
    }
    
    // Tick to process fault
    bus.tick_peripherals(1);
    
    // Check PSC0 output. In mode 6, it should go to Reset Value.
    // psoc0 was 5 (POEN0A=1, POEN0B=1), bit 1 (Fault level) is 0.
    state = bus.pin_mux()->get_state_by_address(0x29, 0); // PSCOUT00 (PD0)
    CHECK(state.drive_level == false);
}

TEST_CASE("AT90PWM316 - EUSART Manchester Decoding") {
    auto machine = Machine::create_for_device("AT90PWM316");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    
    // Enable EUSART RX, Manchester, 16-bit frames
    bus.write_data(0xC9, 0x12); // EUCSRB: EUSART=1, EMCH=1
    bus.write_data(0xC8, 0x0B); // EUCSRA: URxS=11 (16-bit)
    bus.write_data(0xCC, 0);    // MUBRR=0 (16 cycles per bit)
    
    // Claim PD1 as external source (RXD)
    bus.pin_mux()->claim_pin_by_address(0x29, 1, PinOwner::external);
    
    // Initial state: HIGH (Idle)
    bus.pin_mux()->update_pin_by_address(0x29, 1, PinOwner::external, true, true);
    bus.tick_peripherals(1);

    auto send_bit = [&](bool bit) {
        if (bit) {
            bus.pin_mux()->update_pin_by_address(0x29, 1, PinOwner::external, true, false);
            for (int i = 0; i < 8; ++i) bus.tick_peripherals(1);
            bus.pin_mux()->update_pin_by_address(0x29, 1, PinOwner::external, true, true);
            for (int i = 0; i < 8; ++i) bus.tick_peripherals(1);
        } else {
            bus.pin_mux()->update_pin_by_address(0x29, 1, PinOwner::external, true, true);
            for (int i = 0; i < 8; ++i) bus.tick_peripherals(1);
            bus.pin_mux()->update_pin_by_address(0x29, 1, PinOwner::external, true, false);
            for (int i = 0; i < 8; ++i) bus.tick_peripherals(1);
        }
    };
    
    // Send Start Bit (1)
    send_bit(true);

    // Send 0x1234 (LSB first)
    u16 data = 0x1234;
    for (int i = 0; i < 16; ++i) {
        send_bit((data >> i) & 1);
    }
    
    // Final ticks to process the last bit and push to queue
    bus.tick_peripherals(32);
    
    // Read the character: EUDR is the high byte, UDR the low byte
    // (datasheet 18.6.2). Reading UDR clears RXC and the EUCSRC flags.
    u8 high = bus.read_data(0xCE);
    u8 low = bus.read_data(0xC6);
    u16 received = (static_cast<u16>(high) << 8) | low;
    
    CHECK(received == 0x1234);
}

TEST_CASE("AT90PWM316 - PSC PAOC Fault Bypass") {
    auto machine = Machine::create_for_device("AT90PWM316");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    
    const u16 pctl0 = 0xDB;
    const u16 psoc0 = 0xD0;
    const u16 ocrsa0 = 0xD2;
    const u16 ocrra0 = 0xD4;
    const u16 ocrrb0 = 0xD8;
    
    // Set 50% duty cycle (TOP=100, RA=50)
    bus.write_data(ocrrb0 + 1, 0); bus.write_data(ocrrb0, 100);
    bus.write_data(ocrsa0 + 1, 0); bus.write_data(ocrsa0, 0);
    bus.write_data(ocrra0 + 1, 0); bus.write_data(ocrra0, 50);
    
    // Enable Output A, Fault Level = LOW (PSOC bit 1 = 0)
    bus.write_data(psoc0, 0x01); 
    
    // Deactivate fault input (High level is inactive for PELEV=0)
    for (auto* p : bus.peripherals()) {
        if (auto* psc = dynamic_cast<Psc*>(p)) {
            if (psc->name() == "PSC0" || psc->name() == "PSC") {
                psc->notify_fault(true, 0); // Fault A = true (inactive)
            }
        }
    }
    
    // 1. Enable PSC0 with PAOC0A = 0, CLKSEL = 1 (IO Clock)
    bus.write_data(pctl0, 0x03); 
    // Set PSC0 Fault Mode: Fault on Level (Mode 6)
    bus.write_data(0xDC, 0x06); // PFRC0A = 6
    bus.tick_peripherals(1);
    
    // Check output is HIGH (normal operation)
    auto state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true);
    
    // 2. Inject fault directly into PSC (LOW level triggers if PELEV=0)
    for (auto* p : bus.peripherals()) {
        if (auto* psc = dynamic_cast<Psc*>(p)) {
            if (psc->name() == "PSC0" || psc->name() == "PSC") {
                psc->notify_fault(false, 0); // Fault A = false (triggered)
            }
        }
    }
    bus.tick_peripherals(1);
    
    // Check output is now LOW (Fault active, no bypass)
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == false);
    
    // 3. Enable PAOC0A = 1 (Bypass fault)
    bus.write_data(pctl0, 0x0B); 
    bus.tick_peripherals(1);
    
    // Check output is now HIGH again (Fault bypassed)
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true);
}

TEST_CASE("AT90PWM316 - PSC Blanking Window") {
    auto* device_ptr = DeviceCatalog::find("AT90PWM316");
    REQUIRE(device_ptr != nullptr);
    auto psc_desc = device_ptr->pscs[0];
    psc_desc.blanking_duration = 10; // 10 cycles of blanking

    DeviceDescriptor custom_device = *device_ptr;
    custom_device.pscs[0] = psc_desc;

    auto machine = std::make_unique<Machine>(custom_device);
    REQUIRE(machine != nullptr);

    auto& bus = machine->bus();

    u16 pctl0 = 0xDB;
    u16 ocrsa0 = 0xD2;
    u16 ocrra0 = 0xD4;
    u16 pcnf0 = 0xDA;
    u16 psoc0 = 0xD0;

    // Configure PWM: SA=0, RA=50
    // PSC update triggers on LOW byte write
    bus.write_data(ocrsa0 + 1, 0); bus.write_data(ocrsa0, 0);
    bus.write_data(ocrra0 + 1, 0); bus.write_data(ocrra0, 50);
    bus.write_data(psoc0, 0x01); // Enable OutA
    
    // Set Mode: Fault on Level (Mode 6)
    bus.write_data(0xDC, 0x06); // PFRC0A = 6
    
    // 1. Enable PSC and tick to start
    bus.write_data(pctl0, 0x01); // PRUN=1
    bus.tick_peripherals(1);
    
    // Output should be HIGH
    auto state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true);

    // 2. Inject fault during blanking (Switching event just happened at start)
    for (auto* p : bus.peripherals()) {
        if (auto* psc = dynamic_cast<Psc*>(p)) {
            if (psc->name() == "PSC0" || psc->name() == "PSC") {
                psc->notify_fault(false, 0); // Trigger fault
            }
        }
    }
    
    // Tick 5 cycles (Inside blanking window)
    bus.tick_peripherals(5);
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    // Should STILL be HIGH because of blanking
    CHECK(state.drive_level == true);

    // 3. Wait for blanking to expire
    bus.tick_peripherals(6); // Total 11 cycles since switching
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    // Should now be LOW because fault is accepted
    CHECK(state.drive_level == false);
}

TEST_CASE("AT90PWM316 - PSC PBFM Modulation") {
    auto machine = Machine::create_for_device("AT90PWM316");
    auto& bus = machine->bus();
    
    u16 pctl0 = 0xDB;
    u16 ocrsa0 = 0xD2;
    u16 ocrra0 = 0xD4;
    u16 ocrrb0 = 0xD8;
    u16 psoc0 = 0xD0;

    // 1. Configure PWM: TOP=100, Pulse=40 to 60 (Width 20)
    bus.write_data(ocrrb0 + 1, 0); bus.write_data(ocrrb0, 100);
    bus.write_data(ocrsa0 + 1, 0); bus.write_data(ocrsa0, 40);
    bus.write_data(ocrra0 + 1, 0); bus.write_data(ocrra0, 60);
    bus.write_data(psoc0, 0x01); // Enable OutA
    
    // Enable PSC with PBFM (Bit 5 = 0x20)
    bus.write_data(pctl0, 0x23); // PBFM=1, PRUN=1, CLKSEL=1
    
    // Pulse should be 40 to 60 (already centered)
    bus.tick_peripherals(39);
    auto state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == false); // Cycle 39: Not yet at 40
    
    bus.tick_peripherals(1);
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true); // Cycle 40: Start of pulse
    
    bus.tick_peripherals(19);
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true); // Cycle 59: Still inside
    
    bus.tick_peripherals(1);
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == false); // Cycle 60: Past pulse

    // 2. Change registers to NON-CENTERED values: 0 to 20 (Width 20)
    // But PBFM should KEEP it centered at 40 to 60!
    bus.write_data(pctl0, 0x02); // Stop (PBFM remains 0 for now)
    bus.write_data(ocrsa0 + 1, 0); bus.write_data(ocrsa0, 0);
    bus.write_data(ocrra0 + 1, 0); bus.write_data(ocrra0, 20);
    // Restart with PBFM=1
    bus.write_data(pctl0, 0x23); 
    
    // Tick to 45
    bus.tick_peripherals(45);
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    // Should be HIGH because width 20 centered at 100/2=50 is 40..60
    CHECK(state.drive_level == true); 
    
    // Tick past 60
    bus.tick_peripherals(20);
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == false);
}

TEST_CASE("AT90PWM316 - EUSART Manchester Fidelity") {
    auto machine = Machine::create_for_device("AT90PWM316");
    auto& bus = machine->bus();
    
    u16 eucsra = 0xC8;
    u16 eucsrb = 0xC9;
    u16 eucsrc = 0xCA;
    u16 mubrrl = 0xCC;
    u16 mubrrh = 0xCD;
    u16 eudr = 0xCE;

    // 1. Configure EUSART: Manchester, 8-bit, 16MHz clock
    // MUBRR = 0 (16 cycles per bit)
    bus.write_data(mubrrh, 0); bus.write_data(mubrrl, 0);
    // EUCSRA: 8-bit TX (0x30), 8-bit RX (0x03) -> 0x33
    bus.write_data(eucsra, 0x33);
    // EUCSRB: EUSART=1, EMCH=1 -> 0x12
    bus.write_data(eucsrb, 0x12);
    
    // 2. Transmit 0xA5 (10100101). LSB first: 1, 0, 1, 0, 0, 1, 0, 1
    // EUDR = high byte, UDR = low byte (datasheet 18.6.2)
    bus.write_data(eudr, 0x00);
    bus.write_data(0xC6, 0xA5);
    
    // Start bit (1): LOW (8 cycles) then HIGH (8 cycles)
    bus.tick_peripherals(4); // Mid of first half
    auto state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == false);
    
    bus.tick_peripherals(8); // Mid of second half
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true);
    
    // First data bit (1): LOW then HIGH
    bus.tick_peripherals(8); // Mid of first half
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == false);
    
    bus.tick_peripherals(8); // Mid of second half
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true);
    
    // Second data bit (0): HIGH then LOW
    bus.tick_peripherals(8); // Mid of first half
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true);
    
    bus.tick_peripherals(8); // Mid of second half
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == false);
    
    // 3. Test RX Manchester
    // Inject '1' Start Bit: LOW (8 cycles) then HIGH (8 cycles)
    // Then '0' Bit: HIGH then LOW
    // Then '1' Bit: LOW then HIGH
    // Then rest...
    
    // We'll use a helper to inject pin changes, but here we'll just check TX for now
    // as TX/RX logic is shared in terms of timing and bit definitions.
}

TEST_CASE("AT90PWM316 - PSC High-Resolution 64MHz Fidelity") {
    auto machine = Machine::create_for_device("AT90PWM316");
    auto& bus = machine->bus();

    u16 pctl0 = 0xDB;
    u16 pcnf0 = 0xDA;
    u16 ocrsa0 = 0xD2;
    u16 ocrra0 = 0xD4;
    u16 ocrrb0 = 0xD8;
    u16 psoc0 = 0xD0;
    u16 pllcsr = 0x49;

    // 1. Configure PSC: TOP=100, Pulse=40..60. CLKSEL=1 (High Res)
    bus.write_data(ocrrb0 + 1, 0); bus.write_data(ocrrb0, 100);
    bus.write_data(ocrsa0 + 1, 0); bus.write_data(ocrsa0, 40);
    bus.write_data(ocrra0 + 1, 0); bus.write_data(ocrra0, 60);
    bus.write_data(psoc0, 0x01); // Enable OutA
    
    // Enable High Res (Bit 1 of PCNF0 = CLKSEL)
    bus.write_data(pcnf0, 0x02);
    // Start PSC
    bus.write_data(pctl0, 0x01); // PRUN=1
    
    // 2. PLL is OFF. PSC should run at 1x frequency?
    // In our implementation, if CLKSEL=1 but !PLOCK, it runs at 1x.
    bus.tick_peripherals(39);
    auto state = bus.pin_mux()->get_state_by_address(0x29, 1);
    CHECK(state.drive_level == false); // Not yet at 40
    
    // 3. Enable PLL
    bus.write_data(pllcsr, 0x02); // PLLE=1
    bus.tick_peripherals(16500); // Wait for lock (16000 cycles) + some margin
    
    // Now PLOCK should be 1. PSC runs at 4x speed.
    // We are at cycle ~190 total.
    // If it was at cycle 40 in 1x speed, it's now moving 4x faster.
    
    // Let's reset PSC and test from clean lock
    bus.write_data(pctl0, 0x02); // Stop
    bus.write_data(pctl0, 0x03); // Start
    
    // In High Res mode (4x), 10 I/O cycles = 40 PSC cycles.
    // So 10 I/O cycles should reach the start of the pulse (40).
    bus.tick_peripherals(9);
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == false); // Cycle 9*4 = 36
    
    bus.tick_peripherals(1);
    state = bus.pin_mux()->get_state_by_address(0x29, 0);
    CHECK(state.drive_level == true); // Cycle 10*4 = 40
}

TEST_CASE("AT90PWM316 - Analog Comparator Fault Triggering") {
    auto machine = Machine::create_for_device("AT90PWM316");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    auto& pin_mux = *bus.pin_mux();

    // Get PSC0 and AC0 from the machine's peripherals
    auto pscs = machine->peripherals_of_type<Psc>();
    AnalogComparator* ac0_ptr = nullptr;
    for (auto* ac : machine->peripherals_of_type<AnalogComparator>()) {
        if (ac->name() == "AC0") {
            ac0_ptr = ac;
            break;
        }
    }
    
    REQUIRE(!pscs.empty());
    REQUIRE(ac0_ptr != nullptr);
    
    Psc& psc = *pscs[0];
    AnalogComparator& ac0 = *ac0_ptr;
    ac0.connect_psc_fault(psc);

    // 1. Setup PSC0
    bus.write_data(0xDA, 0x00); // PCONF0: Normal mode
    bus.write_data(0xDC, 0x47); // PFRC0A: PAFE=1, PRFM=7 (Fault on Level, No Auto Restart)
    bus.write_data(0xD0, 0x01); // PSOC0: POUT0A=1
    bus.write_data(0xD3, 0); bus.write_data(0xD2, 10); // OCR0SA = 10
    bus.write_data(0xD5, 0); bus.write_data(0xD4, 100); // OCR0RA = 100 (Long pulse)
    bus.write_data(0xDB, 0x01); // PCTL0: PRUN=1

    // Run enough cycles to get the PSC started and past OCR0SA (10)
    // Internal PSC clock is usually 4x or 8x CPU. 
    // Manual ticks on bus are 1:1 with peripheral ticks.
    bus.tick_peripherals(20); 
    
    // Check outputs (PSC should be driving high)
    // PSCOUT0A is PD1 (0x29, 1)
    // 2. Enable AC0
    bus.write_data(0xAD, 0x80); // AC0CON: AC0EN=1

    // 3. Trigger AC0 Fault
    // AC0 positive input is PB2 (0x23, 2), negative is PB3 (0x23, 3)
    pin_mux.update_analog_pin_by_address(0x23, 2, PinOwner::external, 0.8);
    pin_mux.update_analog_pin_by_address(0x23, 3, PinOwner::external, 0.2);
    
    // Tick to propagate analog levels and evaluate AC
    // Propagation delay is 2 cycles by default.
    bus.tick_peripherals(2); 
    
    // AC0 output should be high
    u8 acsr = ac0.read(0x50);
    CHECK((acsr & 0x01) != 0); 

    // Check outputs (PSC should be faulted LOW)
    PinState state = pin_mux.get_state_by_address(0x29, 1);
    printf("DEBUG: PSC Counter: %d, Pin D1 Drive: %d, ACSR0: %02x\n", 
           bus.read_data(0xDF), (int)state.drive_level, acsr);
    
    CHECK(state.drive_level == false); 

    // 5. Clear Fault (Positive < Negative)
    pin_mux.update_analog_pin_by_address(0x23, 2, PinOwner::external, 0.1);
    bus.tick_peripherals(1); 
    
    CHECK((bus.read_data(0x50) & 0x01) == 0);

    // PSC remains faulted in this mode until counter reaches end or reset
    bus.tick_peripherals(1);
    state = pin_mux.get_state_by_address(0x29, 1);
    CHECK(state.drive_level == false);
}

TEST_CASE("AT90PWM316 - DAC Fidelity and Left Adjust") {
    auto machine = Machine::create_for_device("AT90PWM316");
    auto& bus = machine->bus();
    
    u16 dacon = 0xAA;
    u16 dacl = 0xAB;
    u16 dach = 0xAC;
    
    auto dacs = machine->peripherals_of_type<Dac>();
    REQUIRE(!dacs.empty());
    
    // 1. Basic 10-bit right-adjust (DALA=0)
    bus.write_data(dacon, 0x01); // DAEN=1, DALA=0
    bus.write_data(dacl, 0xFF);
    bus.write_data(dach, 0x03); // 1023 total
    
    CHECK(dacs[0]->voltage() == doctest::Approx(1023.0 / 1024.0));
    
    // 2. Left Adjust (DALA=1)
    bus.write_data(dacon, 0x05); // DAEN=1, DALA=1
    // 1023 in left-adjust: 
    // DACH = 0xFF (top 8 bits)
    // DACL = 0xC0 (bottom 2 bits in top of byte)
    bus.write_data(dacl, 0xC0);
    bus.write_data(dach, 0xFF);
    
    CHECK(dacs[0]->voltage() == doctest::Approx(1023.0 / 1024.0));
    
    // 3. Middle value (Left Adjust)
    bus.write_data(dacl, 0x00);
    bus.write_data(dach, 0x80); // 512
    CHECK(dacs[0]->voltage() == doctest::Approx(0.5).epsilon(0.01));

    // 4. Auto Trigger
    // Reset to 0
    bus.write_data(dacon, 0x05); // DALA=1
    bus.write_data(dach, 0x00); bus.write_data(dacl, 0x00);
    CHECK(dacs[0]->voltage() == 0.0);

    // Setup trigger on AC0 (DATS=0)
    bus.write_data(dacon, 0x85); // DAATE=1, DALA=1, DAEN=1
    bus.write_data(dach, 0xFF); bus.write_data(dacl, 0xC0); // 1023 in buffer
    
    CHECK(dacs[0]->voltage() == 0.0); // Should not update until triggered
    
    dacs[0]->notify_auto_trigger(AdcAutoTriggerSource::analog_comparator);
    CHECK(dacs[0]->voltage() == doctest::Approx(1023.0 / 1024.0));
}

TEST_CASE("AT90PWM316 - OpAmp Gain and Fidelity") {
    auto machine = Machine::create_for_device("AT90PWM316");
    REQUIRE(machine != nullptr);
    auto& bus = machine->bus();
    auto& pin_mux = machine->pin_mux();
    auto amps = machine->peripherals_of_type<vioavr::core::At90Amplifier>();
    REQUIRE(amps.size() == 2);

    const u16 amp0csr = 0x76;

    // 1. Initial State
    CHECK(amps[0]->voltage_out() == 0.0);
    CHECK(!amps[0]->is_enabled());

    // 2. Setup inputs
    // PB3 = 0.1V, PB4 = 0.05V
    pin_mux.update_analog_pin_by_address(0x23, 3, PinOwner::external, 0.1);
    pin_mux.update_analog_pin_by_address(0x23, 4, PinOwner::external, 0.05);

    // 3. Enable Amp0 with Gain x10 (AMP0G = 01)
    bus.write_data(amp0csr, 0x90); // AMP0EN=1, AMP0G=01
    
    machine->run(1);
    
    // (0.1 - 0.05) * 10 = 0.5V
    CHECK(amps[0]->voltage_out() == doctest::Approx(0.5));
    CHECK(amps[0]->is_enabled());

    // 4. Change Gain to x5 (AMP0G = 00)
    bus.write_data(amp0csr, 0x80); // AMP0EN=1, AMP0G=00
    machine->run(1);
    // (0.1 - 0.05) * 5 = 0.25V
    CHECK(amps[0]->voltage_out() == doctest::Approx(0.25));

    // 5. Change Gain to x20 (AMP0G = 10)
    bus.write_data(amp0csr, 0xA0); // AMP0EN=1, AMP0G=10
    machine->run(1);
    // (0.1 - 0.05) * 20 = 1.0V
    CHECK(amps[0]->voltage_out() == doctest::Approx(1.0));

    // 6. Test Clipping
    pin_mux.update_analog_pin_by_address(0x23, 3, PinOwner::external, 0.2); // Pos = 0.2V
    machine->run(1);
    // (0.2 - 0.05) * 20 = 3.0V (within 5.0V Vref rail)
    CHECK(amps[0]->voltage_out() == doctest::Approx(3.0));

    // 7. Disable
    bus.write_data(amp0csr, 0x00);
    machine->run(1);
    CHECK(amps[0]->voltage_out() == 0.0);
    CHECK(!amps[0]->is_enabled());
}

TEST_CASE("AT90PWM316 - PSC Four-Ramp Mode Fidelity") {
    auto machine = Machine::create_for_device("AT90PWM316");
    auto& bus = machine->bus();
    
    // Addresses for PSC0
    const u16 pctl0 = 0xDB;
    const u16 pcnf0 = 0xDA;
    const u16 pifr0 = 0xA0;
    const u16 ocrsa0 = 0xD2;
    const u16 ocrra0 = 0xD4;
    const u16 ocrsb0 = 0xD6;
    const u16 ocrrb0 = 0xD8;

    // 1. Configure Four-Ramp Mode (PMODE=2)
    bus.write_data(pcnf0, 0x10); // PMODE=2 (0b10 << 3 = 0x10)
    
    // Set per-ramp durations: 10, 20, 30, 40 cycles (counter resets to 0 on each transition)
    bus.write_data(ocrsa0 + 1, 0); bus.write_data(ocrsa0, 10);
    bus.write_data(ocrra0 + 1, 0); bus.write_data(ocrra0, 20);
    bus.write_data(ocrsb0 + 1, 0); bus.write_data(ocrsb0, 30);
    bus.write_data(ocrrb0 + 1, 0); bus.write_data(ocrrb0, 40);

    // Start PSC
    bus.write_data(pctl0, 0x01); // PRUN=1

    // 2. Verify Ramp 0 (0 -> 10)
    bus.tick_peripherals(5);
    u8 pifr = bus.read_data(pifr0);
    CHECK(((pifr >> 1) & 0x03) == 0); // Ramp 0
    
    bus.tick_peripherals(5); // Total 10. Just finished Ramp 0, reset counter to 0, transitioned to Ramp 1
    pifr = bus.read_data(pifr0);
    CHECK(((pifr >> 1) & 0x03) == 1); // Ramp 1
    
    // 3. Verify Ramp 1 (0 -> 20)
    bus.tick_peripherals(19); // Total 29
    pifr = bus.read_data(pifr0);
    CHECK(((pifr >> 1) & 0x03) == 1); 
    
    bus.tick_peripherals(1); // Total 30. Reset counter to 0, transition to Ramp 2
    pifr = bus.read_data(pifr0);
    CHECK(((pifr >> 1) & 0x03) == 2); // Ramp 2
    
    // 4. Verify Ramp 2 (0 -> 30)
    bus.tick_peripherals(30); // Total 60. Reset counter to 0, transition to Ramp 3
    pifr = bus.read_data(pifr0);
    CHECK(((pifr >> 1) & 0x03) == 3); // Ramp 3
    
    // 5. Verify Ramp 3 (0 -> 40)
    bus.tick_peripherals(39); // Total 99
    pifr = bus.read_data(pifr0);
    CHECK(((pifr >> 1) & 0x03) == 3); 
    CHECK((pifr & 0x01) == 0); // PEOP (End of Cycle) not yet set
    
    bus.tick_peripherals(1); // Total 100. End of Cycle, back to Ramp 0
    pifr = bus.read_data(pifr0);
    CHECK(((pifr >> 1) & 0x03) == 0); // Back to Ramp 0
    CHECK((pifr & 0x01) != 0); // PEOP set
}

TEST_CASE("Analog Comparator Propagation and Hysteresis Fidelity") {
    auto machine = Machine::create_for_device("AT90PWM316");
    auto& bus = machine->bus();
    auto& pin_mux = *bus.pin_mux();
    
    auto acs = machine->peripherals_of_type<AnalogComparator>();
    REQUIRE(!acs.empty());
    AnalogComparator& ac0 = *acs[0];
    
    // PB2 (Pos) = 0.5V, PB3 (Neg) = 0.5V
    pin_mux.update_analog_pin_by_address(0x23, 2, PinOwner::external, 0.5);
    pin_mux.update_analog_pin_by_address(0x23, 3, PinOwner::external, 0.5);
    
    // Setup AC0
    bus.write_data(0x50, 0x00); // Global enable (ACD=0)
    bus.write_data(0xAD, 0x82); // AC0EN=1, ACHYST=01 (~20mV hysteresis)
    bus.tick_peripherals(20);
    
    // 1. Test Rising Threshold (0.5V + 20mV = 0.504V)
    pin_mux.update_analog_pin_by_address(0x23, 2, PinOwner::external, 0.502); // 10mV diff (Below 20mV)
    bus.tick_peripherals(10);
    CHECK((ac0.read(0x50) & 0x01) == 0);
    
    pin_mux.update_analog_pin_by_address(0x23, 2, PinOwner::external, 0.53); // 30mV diff (Above 20mV threshold)
    // Should NOT be high yet (needs 2 cycles)
    bus.tick_peripherals(1);
    CHECK((ac0.read(0x50) & 0x01) == 0);
    
    bus.tick_peripherals(1);
    CHECK((ac0.read(0x50) & 0x01) != 0); // Now High
    
    // 2. Test Glitch Rejection (Pulse shorter than 2 cycles)
    pin_mux.update_analog_pin_by_address(0x23, 2, PinOwner::external, 0.45); // Drop below
    bus.tick_peripherals(1); // 1 cycle passed
    pin_mux.update_analog_pin_by_address(0x23, 2, PinOwner::external, 0.55); // Back up before delay expired
    bus.tick_peripherals(10);
    CHECK((ac0.read(0x50) & 0x01) != 0); // Should stay High (glitch rejected)
    
    // 3. Test Falling Threshold (0.5V - 20mV = 0.496V)
    pin_mux.update_analog_pin_by_address(0x23, 2, PinOwner::external, 0.498); // 10mV diff (Within hysteresis)
    bus.tick_peripherals(10);
    CHECK((ac0.read(0x50) & 0x01) != 0);
    
    pin_mux.update_analog_pin_by_address(0x23, 2, PinOwner::external, 0.48); // Below
    bus.tick_peripherals(2);
    CHECK((ac0.read(0x50) & 0x01) == 0); // Now Low
}
