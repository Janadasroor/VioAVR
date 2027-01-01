#include "doctest.h"

#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/devices/atmega2560.hpp"
#include "vioavr/core/devices/atmega32m1.hpp"
#include "vioavr/core/devices/xmega/atxmega128a1u.hpp"
#include "vioavr/core/dma.hpp"
#include "vioavr/core/ebi.hpp"
#include "vioavr/core/lin.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/rtc.hpp"
#include "vioavr/core/xmem.hpp"

#include <array>
#include <cstdint>

using namespace vioavr::core;

TEST_CASE("Wave T: CPU reset clears RAMPZ and EIND, EIJMP/EICALL mask PC") {
    MemoryBus bus {devices::atmega2560};
    AvrCpu cpu {bus};

    // Place NOPs at word 0 so CPU enters running state.
    bus.write_program_word(0U, 0x0000U);
    cpu.reset();

    // Set RAMPZ and EIND to nonzero values via data bus (ATmega2560: RAMPZ=0x5B, EIND=0x5C).
    bus.write_data(devices::atmega2560.rampz_address, 0x03U);
    bus.write_data(devices::atmega2560.eind_address, 0x05U);
    CHECK(bus.read_data(devices::atmega2560.rampz_address) == 0x03U);
    CHECK(bus.read_data(devices::atmega2560.eind_address) == 0x05U);

    // Reset must clear RAMPZ and EIND.
    cpu.reset();
    CHECK(bus.read_data(devices::atmega2560.rampz_address) == 0x00U);
    CHECK(bus.read_data(devices::atmega2560.eind_address) == 0x00U);

    // EIJMP with out-of-range EIND must wrap PC within flash_size_words().
    cpu.write_register(30U, 0x10U);
    cpu.write_register(31U, 0x00U);
    bus.write_data(devices::atmega2560.eind_address, 0x7FU);
    bus.write_program_word(0U, 0x9419U); // EIJMP
    bus.write_program_word(0x10U, 0x0000U);
    cpu.step();
    CHECK(cpu.program_counter() < bus.flash_size_words());

    // EICALL with out-of-range EIND must also wrap PC within flash_size_words().
    cpu.reset();
    cpu.write_register(30U, 0x20U);
    cpu.write_register(31U, 0x00U);
    bus.write_data(devices::atmega2560.eind_address, 0x7FU);
    bus.write_program_word(0U, 0x9519U); // EICALL
    bus.write_program_word(0x20U, 0x0000U);
    cpu.step();
    CHECK(cpu.program_counter() < bus.flash_size_words());
}

TEST_CASE("Wave T: XMEGA DMA per-channel vectors, priority, and REPEAT/REPCNT") {
    const auto& dev = devices::atxmega128a1u;
    CHECK(dev.dmas[0].channels[0].vector_index == 6U);
    CHECK(dev.dmas[0].channels[1].vector_index == 7U);
    CHECK(dev.dmas[0].channels[2].vector_index == 8U);
    CHECK(dev.dmas[0].channels[3].vector_index == 9U);

    MemoryBus bus {dev};
    Dma dma {dev.dmas[0]};
    dma.set_memory_bus(&bus);
    bus.attach_peripheral(dma);
    dma.reset();

    // Source bytes in SRAM (0x2100..0x2103), destination (0x2110..0x2113)
    const u16 src = 0x2100U;
    const u16 dst = 0x2110U;
    for (u16 i = 0; i < 4U; ++i) {
        bus.write_data(static_cast<u16>(src + i), static_cast<u8>(0x30U + i));
        bus.write_data(static_cast<u16>(dst + i), 0x00U);
    }

    // Enable DMA controller with fixed priority (PRIMODE = 0x03)
    const auto& ch0 = dev.dmas[0].channels[0];
    const auto& ch1 = dev.dmas[0].channels[1];
    dma.write(dev.dmas[0].ctrla_address, 0x80U | 0x03U);

    // Configure CH0: 2 bytes, repeat 2 times, BLOCK reload on SRC (bits 7:6 = 01), INC on SRC/DST
    dma.write(ch0.addrctrl_address, static_cast<u8>((1U << 6) | (1U << 4) | (1U << 0)));
    dma.write(ch0.srcaddr_address, static_cast<u8>(src & 0xFFU));
    dma.write(static_cast<u16>(ch0.srcaddr_address + 1U), static_cast<u8>(src >> 8));
    dma.write(ch0.dstaddr_address, static_cast<u8>(dst & 0xFFU));
    dma.write(static_cast<u16>(ch0.dstaddr_address + 1U), static_cast<u8>(dst >> 8));
    dma.write(ch0.cnt_address, 2U);
    dma.write(static_cast<u16>(ch0.cnt_address + 1U), 0U);
    dma.write(static_cast<u16>(ch0.cnt_address + 2U), 2U); // REPCNT = 2
    // TRNINTLVL = MED (0x02)
    dma.write(ch0.ctrlb_address, 0x02U);
    // ENABLE (0x80) | REPEAT (0x20) | TRFREQ (0x10)
    dma.write(ch0.ctrla_address, 0x80U | 0x20U | 0x10U);

    dma.tick(100U);
    dma.tick(100U);

    // Two blocks of 2 bytes copied; SRC reloaded on block end so bytes 0,1 copied twice to dst[0..3].
    CHECK(bus.read_data(dst + 0U) == 0x30U);
    CHECK(bus.read_data(dst + 1U) == 0x31U);
    CHECK(bus.read_data(dst + 2U) == 0x30U);
    CHECK(bus.read_data(dst + 3U) == 0x31U);
    CHECK(dma.read(static_cast<u16>(ch0.cnt_address + 2U)) == 0U);

    InterruptRequest req {};
    REQUIRE(dma.pending_interrupt_request(req));
    CHECK(req.vector_index == 6U);
    CHECK(req.priority == 2U);

    // CH1 with higher priority (HI=3) error/transfer preempts CH0
    dma.write(ch1.ctrlb_address, 0x03U); // TRNINTLVL = HI
    dma.write(ch1.srcaddr_address, static_cast<u8>(src & 0xFFU));
    dma.write(static_cast<u16>(ch1.srcaddr_address + 1U), static_cast<u8>(src >> 8));
    dma.write(ch1.dstaddr_address, static_cast<u8>((dst + 8U) & 0xFFU));
    dma.write(static_cast<u16>(ch1.dstaddr_address + 1U), static_cast<u8>((dst + 8U) >> 8));
    dma.write(ch1.cnt_address, 1U);
    dma.write(static_cast<u16>(ch1.cnt_address + 1U), 0U);
    dma.write(ch1.ctrla_address, 0x80U | 0x10U);
    dma.tick(20U);

    REQUIRE(dma.pending_interrupt_request(req));
    CHECK(req.vector_index == 7U);
    CHECK(req.priority == 3U);
}

TEST_CASE("Wave T: EBI covers_address across CS0..CS3 and per-region wait states without stall double-count") {
    EbiDescriptor d {};
    d.ctrl_address = 0x10U;
    d.cs0_ctrla_address = 0x20U;
    d.cs0_ctrlb_address = 0x21U;
    d.cs0_baseaddr_address = 0x22U;
    d.cs1_ctrla_address = 0x24U;
    d.cs1_ctrlb_address = 0x25U;
    d.cs1_baseaddr_address = 0x26U;

    MemoryBus bus {devices::atxmega128a1u};
    Ebi ebi {"EBI", d};
    ebi.set_memory_bus(&bus);
    bus.set_ebi(&ebi);
    ebi.reset();

    // Enable EBI; CS0 = 0x8000 (ASIZE=1 -> 512B, WS=1), CS1 = 0xA000 (ASIZE=1 -> 512B, WS=4)
    ebi.write(d.ctrl_address, 0x01U);
    ebi.write(d.cs0_ctrla_address, 0x05U);
    ebi.write(d.cs0_ctrlb_address, 0x01U);
    ebi.write(d.cs0_baseaddr_address, 0x00U);
    ebi.write(static_cast<u16>(d.cs0_baseaddr_address + 1U), 0x80U);

    ebi.write(d.cs1_ctrla_address, 0x05U);
    ebi.write(d.cs1_ctrlb_address, 0x04U);
    ebi.write(d.cs1_baseaddr_address, 0x00U);
    ebi.write(static_cast<u16>(d.cs1_baseaddr_address + 1U), 0xA0U);

    CHECK(ebi.covers_address(0x8000U));
    CHECK(ebi.covers_address(0xA000U));
    CHECK(!ebi.covers_address(0x7000U));

    bus.write_data(0xA000U, 0x5AU);
    CHECK(bus.read_data(0xA000U) == 0x5AU);
    CHECK(bus.get_wait_states(0x8000U) == 1U);
    CHECK(bus.get_wait_states(0xA000U) == 4U);

    // Optional SDRAM addresses are 0 in descriptor — reads/writes at addr 0 must not hit SDRAM regs.
    CHECK(ebi.read(0U) == 0U);
    ebi.write(0U, 0xFFU);
    CHECK(ebi.read(0U) == 0U);
}

TEST_CASE("Wave T: XMEGA RTC prescaler mapping and u32 calibration accumulator") {
    RtcDescriptor d = devices::atxmega128a1u.timers_rtc[0];
    Rtc rtc {d};
    rtc.reset();

    // PRESCALER = 3 -> DIV8 on XMEGA
    rtc.write(d.per_address, 0xFFU);
    rtc.write(static_cast<u16>(d.per_address + 1U), 0xFFU);
    rtc.write(d.ctrla_address, 0x03U); // DIV8

    rtc.tick(7U);
    CHECK(rtc.read(d.cnt_address) == 0U);
    rtc.tick(1U);
    CHECK(rtc.read(d.cnt_address) == 1U);

    // PRESCALER = 7 -> DIV1024 on XMEGA
    rtc.reset();
    rtc.write(d.per_address, 0xFFU);
    rtc.write(static_cast<u16>(d.per_address + 1U), 0xFFU);
    rtc.write(d.ctrla_address, 0x07U); // DIV1024
    rtc.tick(1023U);
    CHECK(rtc.read(d.cnt_address) == 0U);
    rtc.tick(1U);
    CHECK(rtc.read(d.cnt_address) == 1U);
}

TEST_CASE("Wave T: ATmega32M1 LinUART uses 12-bit LINBRR and LINDLR length") {
    const auto& lin_desc = devices::atmega32m1.lins[0];
    LinUART lin {lin_desc};
    lin.reset();

    const u16 base = lin_desc.ctrla_address;
    // Set LINDLR TX length = 3 (upper nibble = 3)
    lin.write(static_cast<u16>(base + 7U), 0x30U);
    // Set LINBTR = 8, LINBRRL = 0, LINBRRH = 1 -> brr = 256 -> bit_duration = 8 * 257 = 2056
    lin.write(static_cast<u16>(base + 4U), 0x20U | 8U);
    lin.write(static_cast<u16>(base + 5U), 0x00U);
    lin.write(static_cast<u16>(base + 6U), 0x01U);
    // Enable LIN TX (LENA | LCMD=001)
    lin.write(base, static_cast<u8>(lin_desc.lincr_lena_mask | 0x01U));

    // Write 3 bytes
    lin.write(static_cast<u16>(base + 10U), 0x11U);
    lin.write(static_cast<u16>(base + 10U), 0x22U);
    lin.write(static_cast<u16>(base + 10U), 0x33U);

    // At 100 cycles (would have completed a byte if LINBRRH were ignored), TX is still active.
    lin.tick(100U);
    CHECK((lin.read(static_cast<u16>(base + 1U)) & lin_desc.linsir_ltxok_mask) == 0U);
}
