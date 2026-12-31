#include "doctest.h"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/xmem.hpp"
#include "vioavr/core/devices/atmega2560.hpp"

using namespace vioavr::core;

TEST_CASE("XMEM: Wait State and Sector Partitioning") {
    MemoryBus bus {devices::atmega2560};
    AvrCpu cpu {bus};
    Xmem xmem {devices::atmega2560, cpu.control()};
    
    // Setup and attach
    bus.attach_peripheral(xmem);
    bus.set_xmem(&xmem);
    
    const auto& desc = devices::atmega2560;
    
    // Enable XMEM
    // SRE = 0x80
    // SRL = 2 (bits 6:4 = 0x20). Boundary = 0x2000 * 2 - 1 = 0x3FFF.
    // SRW0 = 1 (1 wait state for LS, bits 1:0 = 0x01)
    // SRW1 = 2 (2 wait states for US, bits 3:2 = 0x08)
    u8 xmcra_val = 0x80 | 0x20 | 0x01 | 0x08;
    bus.write_data(desc.xmem.xmcra_address, xmcra_val);
    
    // Internal SRAM ends at 0x21FF.
    // Ext SRAM starts at 0x2200.
    
    // LS: 0x2200 - 0x3FFF. Try 0x3000.
    CHECK(bus.get_wait_states(0x3000) == 1);
    
    // US: 0x4000 - 0xFFFF. Try 0x5000.
    CHECK(bus.get_wait_states(0x5000) == 2);
    
    // Internal SRAM. Try 0x2000.
    CHECK(bus.get_wait_states(0x2000) == 0);
    
    // 3. Verify R/W to external memory
    bus.write_data(0x5000, 0xA5);
    CHECK(bus.read_data(0x5000) == 0xA5);
    
    // Disable XMEM
    bus.write_data(desc.xmem.xmcra_address, 0x00);
    CHECK(bus.get_wait_states(0x3000) == 0);
    // Should return 0 (disconnected)
    CHECK(bus.read_data(0x5000) == 0);
}

TEST_CASE("XMEM: Address Masking (XMM)") {
    MemoryBus bus {devices::atmega2560};
    AvrCpu cpu {bus};
    Xmem xmem {devices::atmega2560, cpu.control()};
    bus.attach_peripheral(xmem);
    bus.set_xmem(&xmem);
    
    // Enable XMEM with SRE=0x80
    bus.write_data(devices::atmega2560.xmem.xmcra_address, 0x80);
    
    // Set XMM = 1 (release PC7 -> A15 masked)
    // XMCRB = 0x01
    bus.write_data(devices::atmega2560.xmem.xmcrb_address, 0x01);
    
    // Write to a location with A15=0 and A15=1
    // Both should hit masked_address (original & 0x7FFF)
    bus.write_data(0x3000, 0x55);
    CHECK(bus.read_data(0x3000) == 0x55);
    
    // Reading 0xB000 (0x3000 | 0x8000) should return the same value if masked
    CHECK(bus.read_data(0xB000) == 0x55);
    
    // Change XMM to 7 (release PC7..0 -> top 8 bits masked -> 0x00FF)
    bus.write_data(devices::atmega2560.xmem.xmcrb_address, 0x07);
    
    bus.write_data(0x2345, 0xAA);
    CHECK(bus.read_data(0x2345) == 0xAA);
    CHECK(bus.read_data(0x2445) == 0xAA); // Masked to same 0x0045
}

TEST_CASE("XMEM: Bus Keeper (XMBK) does not bank-shift addresses") {
    MemoryBus bus {devices::atmega2560};
    AvrCpu cpu {bus};
    Xmem xmem {devices::atmega2560, cpu.control()};
    bus.attach_peripheral(xmem);
    bus.set_xmem(&xmem);
    
    // Enable XMEM
    bus.write_data(devices::atmega2560.xmem.xmcra_address, 0x80);
    
    // Write with XMBK=0
    bus.write_data(0x4000, 0x11);
    CHECK(bus.read_data(0x4000) == 0x11);
    
    // XMBK=1 enables the bus keeper only; it does NOT shift to a second bank
    bus.write_data(devices::atmega2560.xmem.xmcrb_address, 0x80);
    CHECK(bus.read_data(0x4000) == 0x11);
    bus.write_data(0x4000, 0x22);
    CHECK(bus.read_data(0x4000) == 0x22);
    
    bus.write_data(devices::atmega2560.xmem.xmcrb_address, 0x00);
    CHECK(bus.read_data(0x4000) == 0x22);
}

TEST_CASE("XMEM: XMCRB.XMM Port C Released Pin Mask (ATmega2560 Table 9-4)") {
    MemoryBus bus {devices::atmega2560};
    AvrCpu cpu {bus};
    Xmem xmem {devices::atmega2560, cpu.control()};
    bus.attach_peripheral(xmem);
    bus.set_xmem(&xmem);

    // Disabled -> no Port C pins claimed/released
    CHECK(xmem.released_portc_mask() == 0x00U);

    // Enable XMEM (SRE=0x80)
    bus.write_data(devices::atmega2560.xmem.xmcra_address, 0x80U);
    bus.write_data(devices::atmega2560.xmem.xmcrb_address, 0x00U);
    CHECK(xmem.released_portc_mask() == 0x00U); // none

    bus.write_data(devices::atmega2560.xmem.xmcrb_address, 0x01U);
    CHECK(xmem.released_portc_mask() == 0x80U); // PC7

    bus.write_data(devices::atmega2560.xmem.xmcrb_address, 0x02U);
    CHECK(xmem.released_portc_mask() == 0xC0U); // PC7..PC6

    bus.write_data(devices::atmega2560.xmem.xmcrb_address, 0x07U);
    CHECK(xmem.released_portc_mask() == 0xFFU); // PC7..PC0 all released
}
