#include "doctest.h"
#include "vioavr/core/tca.hpp"
#include "vioavr/core/devices/atmega4809.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/memory_bus.hpp"

using namespace vioavr::core;

TEST_CASE("AVR8X TCA Fidelity: Split Mode Aliasing") {
    Tca tca("TCA0", devices::atmega4809.timers_tca[0]);
    tca.reset();

    // Enable Split Mode
    tca.write(devices::atmega4809.timers_tca[0].ctrld_address, 0x01);
    
    // Write to LCNT (via base address)
    tca.write(devices::atmega4809.timers_tca[0].tcnt_address, 0xAA);
    // Write to HCNT (via base address + 1)
    tca.write(devices::atmega4809.timers_tca[0].tcnt_address + 1, 0xBB);

    // Read back in 16-bit fashion (should be mirrored)
    // TCNT is mapped to same addresses
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 0xAA);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address + 1) == 0xBB);

    // Switch back to normal mode
    tca.write(devices::atmega4809.timers_tca[0].ctrld_address, 0x00);
    // Should still be 0xBBAA if we were reading it as a 16-bit word
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 0xAA);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address + 1) == 0xBB);
}

TEST_CASE("AVR8X TCA Fidelity: Normal Mode Double Buffering") {
    Tca tca("TCA0", devices::atmega4809.timers_tca[0]);
    tca.reset();

    // Enable Timer, Single Slope PWM
    tca.write(devices::atmega4809.timers_tca[0].ctrla_address, 0x01); 
    
    // Set Period to 10 (Counts 0..10, total 11 cycles)
    tca.write(devices::atmega4809.timers_tca[0].period_address, 10);
    tca.write(devices::atmega4809.timers_tca[0].period_address + 1, 0x00);
    
    // Tick to 5
    tca.tick(5);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 5);
    
    // Write PERBUF = 20
    tca.write(devices::atmega4809.timers_tca[0].perbuf_address, 20);
    tca.write(devices::atmega4809.timers_tca[0].perbuf_address + 1, 0x00);
    
    // Active PERIOD should still be 10
    CHECK(tca.read(devices::atmega4809.timers_tca[0].period_address) == 10);
    
    // Tick to reach TCNT=10
    tca.tick(5);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 10);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].period_address) == 10); // Still 10

    // Next tick should trigger UPDATE and reset TCNT to 0
    tca.tick(1);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 0);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].period_address) == 20); // Now 20
}

TEST_CASE("AVR8X TCA Fidelity: Split Mode Independent Counting") {
    Tca tca("TCA0", devices::atmega4809.timers_tca[0]);
    tca.reset();

    // Enable Timer and Split Mode
    tca.write(devices::atmega4809.timers_tca[0].ctrla_address, 0x01);
    tca.write(devices::atmega4809.timers_tca[0].ctrld_address, 0x01);
    
    // LPER = 10 (11 cycles), HPER = 5 (6 cycles); RESTART loads LCNT=LPER, HCNT=HPER
    tca.write(devices::atmega4809.timers_tca[0].period_address, 10);
    tca.write(devices::atmega4809.timers_tca[0].period_address + 1, 5);
    tca.write(devices::atmega4809.timers_tca[0].ctrleset_address, 0x08 | 0x03);
    
    // Tick 6 times (split mode counts DOWN)
    tca.tick(6);
    
    // LCNT counted down 10 -> 4
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 4);
    // HCNT counted down 5 -> 0 -> reloaded 5 on 6th tick
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address + 1) == 5);
    
    // Tick another 5 times (total 11)
    tca.tick(5);
    // LCNT counted down 4 -> 0 -> reloaded 10 on 11th tick
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 10);
}
TEST_CASE("AVR8X TCA Fidelity: Split Mode Dual Interrupts") {
    Tca tca("TCA0", devices::atmega4809.timers_tca[0]);
    tca.reset();

    // Enable Timer and Split Mode
    tca.write(devices::atmega4809.timers_tca[0].ctrla_address, 0x01);
    tca.write(devices::atmega4809.timers_tca[0].ctrld_address, 0x01);
    
    // Enable interrupts: LUNF (bit 0) and HUNF (bit 1)
    tca.write(devices::atmega4809.timers_tca[0].intctrl_address, 0x03);
    
    // LPER = 10, HPER = 5; RESTART loads LCNT=10, HCNT=5
    tca.write(devices::atmega4809.timers_tca[0].period_address, 10);
    tca.write(devices::atmega4809.timers_tca[0].period_address + 1, 5);
    tca.write(devices::atmega4809.timers_tca[0].ctrleset_address, 0x08 | 0x03);
    
    // Tick 6 times -> HUNF should fire
    tca.tick(6);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].intflags_address) & 0x02) != 0);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].intflags_address) & 0x01) == 0);
    
    InterruptRequest req;
    CHECK(tca.pending_interrupt_request(req) == true);
    CHECK(req.vector_index == devices::atmega4809.timers_tca[0].hunf_vector_index);
    
    // Clear HUNF
    tca.write(devices::atmega4809.timers_tca[0].intflags_address, 0x02);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].intflags_address) & 0x03) == 0);
    
    // Tick another 5 times -> LUNF should fire
    tca.tick(5);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].intflags_address) & 0x01) != 0);
    CHECK(tca.pending_interrupt_request(req) == true);
    CHECK(req.vector_index == devices::atmega4809.timers_tca[0].luf_ovf_vector_index);
}

TEST_CASE("AVR8X TCA Fidelity: Software CMD UPDATE via CTRLECLR") {
    Tca tca("TCA0", devices::atmega4809.timers_tca[0]);
    tca.reset();

    // Enable Timer, Single Slope PWM, Period = 10
    tca.write(devices::atmega4809.timers_tca[0].ctrla_address, 0x01);
    tca.write(devices::atmega4809.timers_tca[0].period_address, 10);
    tca.write(devices::atmega4809.timers_tca[0].period_address + 1, 0x00);

    // Write PERBUF = 20
    tca.write(devices::atmega4809.timers_tca[0].perbuf_address, 20);
    tca.write(devices::atmega4809.timers_tca[0].perbuf_address + 1, 0x00);

    // Active PER should still be 10, PERBV flag set
    CHECK(tca.read(devices::atmega4809.timers_tca[0].period_address) == 10);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrlfclr_address) & 0x01) != 0);

    // Software CMD UPDATE via CTRLESET (CMD = bits 3:2 = 0x01 -> 0x04)
    tca.write(devices::atmega4809.timers_tca[0].ctrleset_address, 0x04);

    // PER should now be 20, PERBV cleared
    CHECK(tca.read(devices::atmega4809.timers_tca[0].period_address) == 20);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrlfclr_address) & 0x01) == 0);

    // CMD bits read as 0
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrleclr_address) & 0x0CU) == 0);
}

TEST_CASE("AVR8X TCA Fidelity: Software CMD RESET via CTRLESET") {
    Tca tca("TCA0", devices::atmega4809.timers_tca[0]);
    tca.reset();

    // Enable Timer, tick 5
    tca.write(devices::atmega4809.timers_tca[0].ctrla_address, 0x01);
    tca.write(devices::atmega4809.timers_tca[0].period_address, 10);
    tca.write(devices::atmega4809.timers_tca[0].period_address + 1, 0x00);
    tca.tick(5);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 5);

    // RESET is ignored while the timer is enabled (datasheet 21.5.5):
    // the counter keeps running.
    tca.write(devices::atmega4809.timers_tca[0].ctrleset_address, 0x0C);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 5);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrla_address) & 0x01) != 0);

    // Disabling first lets the hard reset through: TCNT 0, CTRLA cleared.
    tca.write(devices::atmega4809.timers_tca[0].ctrla_address, 0x00);
    tca.write(devices::atmega4809.timers_tca[0].ctrleset_address, 0x0C);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 0);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrla_address) & 0x01) == 0);
}

TEST_CASE("AVR8X TCA Fidelity: Software CMD RESTART via CTRLECLR") {
    Tca tca("TCA0", devices::atmega4809.timers_tca[0]);
    tca.reset();

    // Enable Timer, tick 5
    tca.write(devices::atmega4809.timers_tca[0].ctrla_address, 0x01);
    tca.write(devices::atmega4809.timers_tca[0].period_address, 10);
    tca.write(devices::atmega4809.timers_tca[0].period_address + 1, 0x00);
    tca.tick(5);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 5);

    // Software CMD RESTART via CTRLESET (CMD = bits 3:2 = 0x02 -> 0x08)
    tca.write(devices::atmega4809.timers_tca[0].ctrleset_address, 0x08);

    // TCNT should be 0, timer still enabled
    CHECK(tca.read(devices::atmega4809.timers_tca[0].tcnt_address) == 0);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrla_address) & 0x01) != 0);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrleclr_address) & 0x0CU) == 0);
}

TEST_CASE("AVR8X TCA Fidelity: LUPD blocks software UPDATE") {
    Tca tca("TCA0", devices::atmega4809.timers_tca[0]);
    tca.reset();

    // Enable Timer
    tca.write(devices::atmega4809.timers_tca[0].ctrla_address, 0x01);
    tca.write(devices::atmega4809.timers_tca[0].period_address, 10);
    tca.write(devices::atmega4809.timers_tca[0].period_address + 1, 0x00);

    // Set LUPD via CTRLESET (LUPD = bit 1)
    tca.write(devices::atmega4809.timers_tca[0].ctrleset_address, 0x02);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrleclr_address) & 0x02) != 0);

    // Write PERBUF = 20
    tca.write(devices::atmega4809.timers_tca[0].perbuf_address, 20);
    tca.write(devices::atmega4809.timers_tca[0].perbuf_address + 1, 0x00);

    // Software CMD UPDATE via CTRLESET — should be blocked by LUPD
    tca.write(devices::atmega4809.timers_tca[0].ctrleset_address, 0x04);

    // PER should still be 10 (UPDATE blocked)
    CHECK(tca.read(devices::atmega4809.timers_tca[0].period_address) == 10);

    // Clear LUPD via CTRLECLR (LUPD = bit 1)
    tca.write(devices::atmega4809.timers_tca[0].ctrleclr_address, 0x02);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrleclr_address) & 0x02) == 0);

    // Software CMD UPDATE again — should work now
    tca.write(devices::atmega4809.timers_tca[0].ctrleset_address, 0x04);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].period_address) == 20);
}

TEST_CASE("AVR8X TCA Fidelity: CTRLFSET/CTRLFCLR buffer-valid flags") {
    Tca tca("TCA0", devices::atmega4809.timers_tca[0]);
    tca.reset();

    // CTRLF should start at 0
    CHECK(tca.read(devices::atmega4809.timers_tca[0].ctrlfclr_address) == 0);
    CHECK(tca.read(devices::atmega4809.timers_tca[0].ctrlfset_address) == 0);

    // Set PERBV (bit 0) via CTRLFSET
    tca.write(devices::atmega4809.timers_tca[0].ctrlfset_address, 0x01);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrlfclr_address) & 0x01) != 0);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrlfset_address) & 0x01) != 0);

    // Set CMP0BV (bit 1) and CMP1BV (bit 2)
    tca.write(devices::atmega4809.timers_tca[0].ctrlfset_address, 0x06);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrlfclr_address) & 0x07) == 0x07);

    // Clear PERBV via CTRLFCLR
    tca.write(devices::atmega4809.timers_tca[0].ctrlfclr_address, 0x01);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrlfclr_address) & 0x07) == 0x06);
    CHECK((tca.read(devices::atmega4809.timers_tca[0].ctrlfset_address) & 0x07) == 0x06);
}
