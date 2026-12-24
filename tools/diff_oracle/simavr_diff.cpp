// ATmega328P differential & ISA cycle oracle for VioAVR.
// Standalone (VioAVR vs. AVR ISA manual):
//   g++ -std=c++20 -O2 -Iinclude tools/diff_oracle/simavr_diff.cpp \
//       build/src/core/libvioavr_core.a -o simavr_diff
// With simavr differential cross-check (CI):
//   g++ -std=c++20 -O2 -DUSE_SIMAVR -Iinclude \
//       $(pkg-config --cflags simavr) \
//       tools/diff_oracle/simavr_diff.cpp \
//       build/src/core/libvioavr_core.a \
//       $(pkg-config --libs simavr) -o simavr_diff

#include "vioavr/core/machine.hpp"

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#ifdef USE_SIMAVR
#include <sim_avr.h>
#include <sim_core.h>
#include <sim_elf.h>
#include <cstring>
#endif

using namespace vioavr::core;

namespace {

struct Case {
    std::string name;
    std::vector<u16> words;
    u64 expected_cycles;
    int steps;
    u8 expect_sreg_mask;
    u8 expect_sreg_val;
    int check_reg; // -1 to skip
    u8 expect_reg_val;
};

} // namespace

int main() {
    const std::vector<Case> cases = {
        {"NOP",                    {0x0000},                           1, 1, 0x00, 0x00, -1, 0},
        {"LDI R16, 0x5A",          {0xE50A},                           1, 1, 0x00, 0x00, 16, 0x5A},
        {"ADD R16, R17 (C+H+Z)",   {0xE001, 0xEF1F, 0x0F01},           3, 3, 0x23, 0x23, 16, 0x00},
        {"SUB R16, R17 (Z=1)",     {0xE505, 0xE515, 0x1B01},           3, 3, 0x02, 0x02, 16, 0x00},
        {"MUL R16, R17 (2 cyc)",   {0xE003, 0xE014, 0x9F01},           4, 3, 0x00, 0x00,  0, 12},
        {"RJMP +0 (2 cyc)",        {0xC000},                           2, 1, 0x00, 0x00, -1, 0},
        {"BREQ not taken (1 cyc)", {0x9498, 0xF009},                   2, 2, 0x00, 0x00, -1, 0},
        {"BREQ taken (2 cyc)",     {0x9418, 0xF009},                   3, 2, 0x00, 0x00, -1, 0},
        {"RCALL + RET (3+4 cyc)",  {0xD001, 0xCFFF, 0x9508},           7, 2, 0x00, 0x00, -1, 0},
        {"LDS R16, 0x0100 (2 cyc)",{0x9100, 0x0100},                   2, 1, 0x00, 0x00, -1, 0},
        {"STS 0x0100, R16 (2 cyc)",{0x9300, 0x0100},                   2, 1, 0x00, 0x00, -1, 0},
        {"IN R16, SREG (1 cyc)",   {0xB70F},                           1, 1, 0x00, 0x00, -1, 0},
        {"OUT SREG, R16 (1 cyc)",  {0xBF0F},                           1, 1, 0x00, 0x00, -1, 0},
        {"CPSE not equal (1 cyc)", {0xE001, 0xE012, 0x1301},           3, 3, 0x00, 0x00, -1, 0},
        {"CPSE equal 1w (2 cyc)",  {0xE005, 0xE015, 0x1301, 0x0000},   4, 3, 0x00, 0x00, -1, 0},
        {"CPSE equal 2w (3 cyc)",  {0xE005, 0xE015, 0x1301, 0x9100, 0x0100}, 5, 3, 0x00, 0x00, -1, 0},
        {"IJMP (2 cyc)",           {0xE0E2, 0xE0F0, 0x9409},           4, 3, 0x00, 0x00, -1, 0},
        {"PUSH + POP (2+2 cyc)",   {0x930F, 0x910F},                   4, 2, 0x00, 0x00, -1, 0},
        {"MOVW (1 cyc)",           {0xE102, 0x0118},                   2, 2, 0x00, 0x00,  2, 0x12},
        {"SWAP (1 cyc)",           {0xEA05, 0x9502},                   2, 2, 0x00, 0x00, 16, 0x5A},
    };

    int pass = 0;
    int fail = 0;
#ifdef USE_SIMAVR
    std::cout << "=== ATmega328P Differential Oracle (VioAVR vs. simavr + ISA) ===\n";
#else
    std::cout << "=== ATmega328P Opcode Cycle & State Oracle (AVR ISA Manual) ===\n";
#endif

    for (const auto& c : cases) {
        auto m = Machine::create_for_device("ATmega328P");
        m->bus().load_flash(c.words);
        m->reset();
        // Set SP to RAMEND (0x08FF) for RCALL/RET/PUSH/POP
        m->bus().write_data(0x005DU, 0xFFU);
        m->bus().write_data(0x005EU, 0x08U);
        for (int i = 0; i < c.steps; ++i) (void)m->step();

        const u64 got_cyc = m->cpu().cycles();
        const u8 sreg = m->cpu().sreg();
        const u16 pc_bytes = static_cast<u16>(m->cpu().program_counter() * 2U);
        const u16 sp = static_cast<u16>(m->bus().read_data(0x005DU) | (m->bus().read_data(0x005EU) << 8U));

        bool ok = (got_cyc == c.expected_cycles);
        if (c.expect_sreg_mask != 0) ok = ok && ((sreg & c.expect_sreg_mask) == c.expect_sreg_val);
        if (c.check_reg >= 0) ok = ok && (m->cpu().registers()[c.check_reg] == c.expect_reg_val);

        std::string diff_note;
#ifdef USE_SIMAVR
        avr_t* avr = avr_make_mcu_by_name("atmega328p");
        if (avr != nullptr) {
            avr_init(avr);
            avr->frequency = 16000000;
            std::memset(avr->flash, 0xFF, avr->flashend + 1);
            for (size_t i = 0; i < c.words.size(); ++i) {
                avr->flash[i * 2] = static_cast<uint8_t>(c.words[i] & 0xFFU);
                avr->flash[i * 2 + 1] = static_cast<uint8_t>((c.words[i] >> 8U) & 0xFFU);
            }
            avr->data[0x5D] = 0xFFU;
            avr->data[0x5E] = 0x08U;
            for (int i = 0; i < c.steps; ++i) avr->pc = avr_run_one(avr);

            u8 sim_sreg = 0;
            READ_SREG_INTO(avr, sim_sreg);
            const u16 sim_sp = static_cast<u16>(avr->data[0x5D] | (avr->data[0x5E] << 8U));
            if (avr->cycle != got_cyc) {
                ok = false;
                diff_note += " sim_cyc=" + std::to_string(avr->cycle);
            }
            if (avr->pc != pc_bytes) {
                ok = false;
                diff_note += " sim_pc=" + std::to_string(avr->pc);
            }
            if (sim_sp != sp) {
                ok = false;
                diff_note += " sim_sp=" + std::to_string(sim_sp);
            }
            if (c.expect_sreg_mask != 0 && (sim_sreg & c.expect_sreg_mask) != (sreg & c.expect_sreg_mask)) {
                ok = false;
                diff_note += " sim_sreg=" + std::to_string(sim_sreg);
            }
            for (int r = 0; r < 32; ++r) {
                if (c.check_reg >= 0 && r == c.check_reg && avr->data[r] != m->cpu().registers()[r]) {
                    ok = false;
                    diff_note += " sim_R" + std::to_string(r) + "=" + std::to_string(avr->data[r]);
                }
            }
            avr_terminate(avr);
        }
#else
        (void)pc_bytes;
        (void)sp;
#endif

        if (ok) ++pass;
        else ++fail;

        std::cout << (ok ? "[PASS] " : "[FAIL] ") << std::left << std::setw(26) << c.name
                  << " cyc=" << got_cyc << " (exp " << c.expected_cycles << ")"
                  << " SREG=0x" << std::hex << int(sreg) << std::dec;
        if (c.check_reg >= 0) {
            std::cout << " R" << c.check_reg << "=0x" << std::hex
                      << int(m->cpu().registers()[c.check_reg]) << std::dec;
        }
        if (!diff_note.empty()) std::cout << " | DIFF:" << diff_note;
        std::cout << "\n";
    }

    std::cout << "===============================================================\n";
    std::cout << "SUMMARY: " << pass << " PASS, " << fail << " FAIL\n";
    return fail == 0 ? 0 : 1;
}
