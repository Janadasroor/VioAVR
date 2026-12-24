#include "doctest.h"
#include "vioavr/core/device.hpp"
#include "vioavr/core/avr_cpu.hpp"
#include "vioavr/core/memory_bus.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/timer8.hpp"
#include "vioavr/core/devices/atmega328p.hpp"

TEST_CASE("Timer0 Dual Interrupt (Compare and Overflow) Test")
{
    using vioavr::core::InterruptRequest;
    using vioavr::core::MemoryBus;
    using vioavr::core::Timer8;
    using vioavr::core::devices::atmega328p;

    MemoryBus bus {atmega328p};
    Timer8 timer0 {"TIMER0", atmega328p.timers8[0]};
    bus.attach_peripheral(timer0);
    bus.reset();

    SUBCASE("Simultaneous trigger") {
        bus.write_data(atmega328p.timers8[0].ocra_address, 0x00U);
        bus.write_data(atmega328p.timers8[0].ocrb_address, 0x80U);
        bus.write_data(atmega328p.timers8[0].tcnt_address, 0xFFU);
        bus.write_data(atmega328p.timers8[0].timsk_address, 0x03U); // Enable both OCIE0A and TOIE0
        
        bus.write_data(atmega328p.timers8[0].tccrb_address, 0x01U); // Start clk/1
        bus.tick_peripherals(1U);

        CHECK(timer0.counter() == 0x00U);
        CHECK(timer0.interrupt_flags() == 0x03U); // TOV0 and OCF0A set

        InterruptRequest request {};
        
        // Priority order: Compare Match usually has higher priority (lower vector number) than Overflow
        // For Timer0 on MEGA328: Vector 14 (COMPA), Vector 16 (OVF)
        CHECK(bus.pending_interrupt_request(request));
        CHECK(request.vector_index == atmega328p.timers8[0].compare_a_vector_index);

        // Consume Compare Match
        CHECK(bus.consume_interrupt_request(request));
        CHECK(request.vector_index == atmega328p.timers8[0].compare_a_vector_index);
        CHECK(timer0.interrupt_flags() == 0x01U); // Only TOV0 left

        // Verify Overflow is still pending
        CHECK(bus.pending_interrupt_request(request));
        CHECK(request.vector_index == atmega328p.timers8[0].overflow_vector_index);

        // Consume Overflow
        CHECK(bus.consume_interrupt_request(request));
        CHECK(timer0.interrupt_flags() == 0x00U);
    }
}

TEST_CASE("Timer16 Dual Interrupt (COMPA then RETI then OVF) via AvrCpu::step()")
{
    using vioavr::core::HexImage;
    using vioavr::core::Machine;
    using vioavr::core::u16;
    using vioavr::core::devices::atmega328p;

    auto m = Machine::create_for_device("ATmega328P");
    REQUIRE(m != nullptr);

    // ATmega328P vector addresses (word addresses):
    //   TIMER1_COMPA (vec 11) -> 0x16: LDI R16, 0xAA; RETI
    //   TIMER1_OVF   (vec 13) -> 0x1A: LDI R17, 0x55; RETI
    // Main loop at 0x00: NOP; RJMP -1 (word 0x01)
    std::vector<u16> flash(0x20U, 0x0000U); // NOP
    flash[0x00U] = 0x0000U; // NOP
    flash[0x01U] = 0xCFFFU; // RJMP -1 (stay at 0x01)
    flash[0x16U] = 0xEA0AU;  // LDI R16, 0xAA
    flash[0x17U] = 0x9518U; // RETI
    flash[0x1AU] = 0xE515U; // LDI R17, 0x55
    flash[0x1BU] = 0x9518U; // RETI

    HexImage img {.flash_words = flash, .entry_word = 0U};
    m->bus().load_image(img);
    m->reset();
    m->cpu().set_stack_pointer(0x08FFU);

    // Configure Timer1 with OCR1A=0, TCNT1=0xFFFF, TIMSK1=TOIE1|OCIE1A (0x03), Normal mode clk/1.
    const auto& t1 = atmega328p.timers16[0];
    m->bus().write_data(t1.ocra_address + 1U, 0x00U);
    m->bus().write_data(t1.ocra_address, 0x00U);
    m->bus().write_data(t1.tcnt_address + 1U, 0xFFU);
    m->bus().write_data(t1.tcnt_address, 0xFFU);
    m->bus().write_data(t1.timsk_address, 0x03U);
    m->bus().write_data(t1.tccrb_address, 0x01U); // Start clk/1

    // Advance 1 cycle so TCNT1 wraps 0xFFFF -> 0x0000, setting BOTH OCF1A (bit 1) and TOV1 (bit 0).
    m->bus().tick_peripherals(1U);
    REQUIRE((m->bus().read_data(t1.tifr_address) & 0x03U) == 0x03U);

    // Enable global interrupts (I=1).
    m->cpu().set_sreg(0x80U);

    // Step until both ISRs have executed (should take < 15 instructions).
    for (int i = 0; i < 20; ++i) {
        m->step();
        if (m->cpu().registers()[16] == 0xAAU && m->cpu().registers()[17] == 0x55U) {
            break;
        }
    }

    CHECK(m->cpu().registers()[16] == 0xAAU); // TIMER1_COMPA_vect ran
    CHECK(m->cpu().registers()[17] == 0x55U); // TIMER1_OVF_vect ran after RETI + 1-instr delay
}
