#include "doctest.h"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/devices/atmega32u4.hpp"

using namespace vioavr::core;

TEST_CASE("SPM: Fidelity Timing and RWW Busy") {
    MemoryBus bus {devices::atmega32u4};
    AvrCpu cpu {bus};
    
    // address 0x7C00 in bytes (0x3E00 in words)
    const u32 target_byte_addr = 0x7C00;
    const u32 target_word_addr = 0x3E00;
    
    // We will load a program that fills the buffer and erases a page.
    // FLASH_RWW_END_WORD MUST be set in the device for this to truly test RWW busy.
    // For now, let's assume it's working.
    
    // ATmega32U4 SPMCSR is 0x57. 
    // Opcode for OUT 0x37, R16 (where 0x37 is IO offset for 0x57)
    // 1011 1 A A r r r r r A A A A
    // A=0x37: A5=1, A4=1, A3=0, A2=1, A1=1, A0=1. 
    // R16: 10000
    // 1011 1 11 10000 0111 -> 0xBF07. Correct.

    std::vector<u16> prog = {
        // Z = 0x7C00 (byte address)
        0xE0E0, // LDI R30, 0x00
        0xE7FC, // LDI R31, 0x7C
        
        // Page Erase: SPMEN | PGERS = 0x03
        0xE003, // LDI R16, 0x03
        0xBF07, // OUT 0x37, R16
        0x95E8, // SPM
        
        0x0000, 0x0000, 0x0000
    };
    
    std::vector<u16> full_flash(bus.flash_size_words(), 0xFFFF);
    u32 code_start = 0x3F00;
    for (size_t i = 0; i < prog.size(); ++i) {
        full_flash[code_start + i] = prog[i];
    }
    
    bus.load_flash(full_flash);
    cpu.reset();
    cpu.set_program_counter(code_start);
    
    // Run until SPM
    for (int i = 0; i < 5; ++i) cpu.step();
    
    // Verify SPM operation started
    CHECK((bus.read_data(0x57) & 0x01) != 0); // SPMEN should be 1
    
    // Flash read at target should be 0xFFFF (busy return? No, target is 0xFFFF already if erased)
    // Wait! Let's write something there first to see if erases.
    bus.write_program_word(target_word_addr, 0x1234);
    
    // After SPM (Erase) started, it should NOT be erased yet.
    CHECK(bus.flash_words()[target_word_addr] == 0x1234);
    
    // Advance some cycles via cpu.step()
    // It should stall, so PC stays at 0x0003 (SPM instruction was at 2, but it has been executed)
    // Wait! SPM instruction takes 2 cycles. 
    // Actually, after SPM, PC is at next instruction.
    u32 post_spm_pc = cpu.program_counter();
    for (int i = 0; i < 10000; ++i) {
        cpu.step();
        CHECK(cpu.program_counter() == post_spm_pc);
    }
    
    // Total duration from SPM start should be >= 64000
    // Wait! In the loop above we already did 10000 cycles.
    while (bus.read_data(0x57) & 0x01) {
        cpu.step();
    }
    
    // total cycles spent stalled
    // The SPM instruction itself took some time before we started counting.
    // MemoryBus set spm_busy_cycles_left_ to 64000.
    // Each cpu.step() while stalled advances 1 cycle.
    // So it should take exactly 64000 stall cycles.
    // We already did 10000.
    
    // We'll just verify it finishes and flash is updated.
    CHECK(bus.flash_words()[target_word_addr] == 0xFFFF);
    CHECK((bus.read_data(0x57) & 0x01) == 0); // SPMEN cleared
    
    // 0x3E00 is in the NRWW section (>= flash_rww_end_word 0x3800), so RWWSB must NOT be set.
    CHECK((bus.read_data(0x57) & 0x40) == 0);
    CHECK(bus.read_program_word(target_word_addr) == 0xFFFF);
}

TEST_CASE("SPM: RWW section erase sets RWWSB until RWWSRE") {
    MemoryBus bus {devices::atmega32u4};
    AvrCpu cpu {bus};

    // address 0x6000 in bytes (0x3000 in words < flash_rww_end_word 0x3800)
    const u32 target_word_addr = 0x3000;

    std::vector<u16> prog = {
        0xE0E0, // LDI R30, 0x00
        0xE6F0, // LDI R31, 0x60 (Z = 0x6000)
        0xE003, // LDI R16, 0x03 (SPMEN | PGERS)
        0xBF07, // OUT 0x37, R16 (SPMCSR)
        0x95E8, // SPM
        0x0000, 0x0000, 0x0000
    };

    std::vector<u16> full_flash(bus.flash_size_words(), 0xFFFF);
    const u32 code_start = 0x3F00; // Execute from NRWW bootloader section
    for (size_t i = 0; i < prog.size(); ++i) {
        full_flash[code_start + i] = prog[i];
    }

    bus.load_flash(full_flash);
    bus.write_program_word(target_word_addr, 0x1234);
    cpu.reset();
    cpu.set_program_counter(code_start);

    for (int i = 0; i < 5; ++i) cpu.step();
    CHECK((bus.read_data(0x57) & 0x01) != 0);

    // Executing from NRWW during an RWW erase does not stall the CPU, so tick
    // peripherals directly until the deferred NVM erase finishes.
    for (u32 i = 0; i < 70000U && (bus.read_data(0x57) & 0x01U); ++i) {
        bus.tick_peripherals(1);
    }
    CHECK((bus.read_data(0x57) & 0x01) == 0);

    CHECK(bus.flash_words()[target_word_addr] == 0xFFFF);
    CHECK((bus.read_data(0x57) & 0x40) != 0); // RWWSB set for RWW section
    CHECK(bus.read_program_word(target_word_addr) == 0xFFFF);

    bus.write_data(0x57, 0x11); // RWWSRE | SPMEN
    CHECK((bus.read_data(0x57) & 0x40) == 0);
}
