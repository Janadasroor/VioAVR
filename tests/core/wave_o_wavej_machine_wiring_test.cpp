#include "doctest.h"
#include "vioavr/core/clkctrl.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/hires.hpp"
#include "vioavr/core/machine.hpp"
#include "vioavr/core/port_mux.hpp"
#include "vioavr/core/sigrow.hpp"
#include "vioavr/core/tc.hpp"
#include "vioavr/core/tce.hpp"
#include "vioavr/core/wex.hpp"

#include <vector>

using namespace vioavr::core;

namespace {

inline u16 encode_ldi(u8 rd, u8 imm) {
    return static_cast<u16>(0xE000U | ((imm & 0xF0U) << 4U) | ((rd - 16U) << 4U) | (imm & 0x0FU));
}

inline void emit_sts(std::vector<u16>& prog, u16 addr, u8 rr) {
    prog.push_back(static_cast<u16>(0x9200U | ((rr & 0x1FU) << 4U)));
    prog.push_back(addr);
}

inline void emit_lds(std::vector<u16>& prog, u8 rd, u16 addr) {
    prog.push_back(static_cast<u16>(0x9000U | ((rd & 0x1FU) << 4U)));
    prog.push_back(addr);
}

inline u16 encode_out(u8 io_addr, u8 rr) {
    return static_cast<u16>(0xB800U | ((io_addr & 0x30U) << 5U) | ((rr & 0x1FU) << 4U) | (io_addr & 0x0FU));
}

inline void emit_ccp_sts(std::vector<u16>& prog, u8 ccp_io_addr, u16 addr, u8 value, u8 tmp_reg = 16U) {
    prog.push_back(encode_ldi(tmp_reg, 0xD8U)); // CCP_IOREG_gc
    prog.push_back(encode_out(ccp_io_addr, tmp_reg));
    prog.push_back(encode_ldi(tmp_reg, value));
    emit_sts(prog, addr, tmp_reg);
}

void run_program(Machine& m, const std::vector<u16>& prog) {
    m.bus().load_flash(prog);
    m.cpu().set_program_counter(0U);
    while (m.cpu().program_counter() < prog.size()) {
        m.step();
    }
}

} // namespace

TEST_CASE("Wave O: AVR-DA Machine wires Dx ClkCtrl, extended PortMux, SigRow, and UserRow end-to-end") {
    auto machine = Machine::create_for_device("avr128da28");
    REQUIRE(machine != nullptr);

    REQUIRE(machine->clk_ctrl() != nullptr);
    CHECK(machine->clk_ctrl()->dx_ex_mode());
    CHECK(machine->clk_ctrl()->cpu_frequency_hz() == 4'000'000U);

    REQUIRE(machine->port_mux() != nullptr);
    REQUIRE(machine->sig_row() != nullptr);
    REQUIRE(machine->user_row() != nullptr);

    std::vector<u16> prog;
    // CCP-protected OSCHFCTRLA (0x0068): FRQSEL = 0x09 (24 MHz) | AUTOTUNE (0x01)
    emit_ccp_sts(prog, 0x34U, 0x0068U, static_cast<u8>((0x09U << ClkCtrl::OSCHF_FRQSEL_SHIFT) | ClkCtrl::OSCHF_AUTOTUNE_MASK));
    // CCP-protected OSCHFTUNE (0x0069): 0x15
    emit_ccp_sts(prog, 0x34U, 0x0069U, 0x15U);
    // CCP-protected PLLCTRLA (0x0070): MULFAC = 1 (2x) -> 48 MHz
    emit_ccp_sts(prog, 0x34U, 0x0070U, 0x01U);
    // Read MCLKSTATUS (0x0063) into r17
    emit_lds(prog, 17U, 0x0063U);

    // Extended PortMux routes on AVR-DA
    prog.push_back(encode_ldi(16U, 0x12U)); emit_sts(prog, 0x05E1U, 16U); // CCLROUTEA
    prog.push_back(encode_ldi(16U, 0x23U)); emit_sts(prog, 0x05E3U, 16U); // ACROUTEA
    prog.push_back(encode_ldi(16U, 0x34U)); emit_sts(prog, 0x05E8U, 16U); // TCDROUTEA
    prog.push_back(encode_ldi(16U, 0x45U)); emit_sts(prog, 0x05E4U, 16U); // SPIROUTEA
    prog.push_back(encode_ldi(16U, 0x56U)); emit_sts(prog, 0x05E5U, 16U); // TWIROUTEA
    prog.push_back(encode_ldi(16U, 0x67U)); emit_sts(prog, 0x05E9U, 16U); // USARTROUTEB
    emit_lds(prog, 18U, 0x05E1U);
    emit_lds(prog, 19U, 0x05E8U);
    emit_lds(prog, 20U, 0x05E9U);

    // SigRow reads (0x1100..0x1102 = 1E 97 0A, 0x1120 = TEMPSENSE0 = 0x20) + attempted write
    emit_lds(prog, 21U, 0x1100U);
    emit_lds(prog, 22U, 0x1101U);
    emit_lds(prog, 23U, 0x1102U);
    emit_lds(prog, 24U, 0x1120U);
    prog.push_back(encode_ldi(16U, 0xAAU));
    emit_sts(prog, 0x1100U, 16U);
    emit_lds(prog, 25U, 0x1100U);

    // UserRow write/read at 0x1080
    prog.push_back(encode_ldi(16U, 0x5AU));
    emit_sts(prog, 0x1080U, 16U);
    emit_lds(prog, 26U, 0x1080U);

    run_program(*machine, prog);

    // ClkCtrl verification
    CHECK(machine->clk_ctrl()->cpu_frequency_hz() == 24'000'000U);
    CHECK(machine->clk_ctrl()->oschf_tune() == 0x15U);
    CHECK(machine->clk_ctrl()->pll_ready());
    CHECK(machine->clk_ctrl()->pll_frequency_hz() == 48'000'000U);
    CHECK((machine->cpu().registers()[17U] & ClkCtrl::OSCHFS_MASK) != 0U);
    CHECK((machine->cpu().registers()[17U] & ClkCtrl::PLLS_MASK) != 0U);

    // PortMux extended routes verification
    CHECK(machine->cpu().registers()[18U] == 0x12U);
    CHECK(machine->cpu().registers()[19U] == 0x34U);
    CHECK(machine->cpu().registers()[20U] == 0x67U);

    // SigRow verification (read-only)
    CHECK(machine->cpu().registers()[21U] == 0x1EU);
    CHECK(machine->cpu().registers()[22U] == 0x97U);
    CHECK(machine->cpu().registers()[23U] == 0x0AU);
    CHECK(machine->cpu().registers()[24U] == 0x20U);
    CHECK(machine->cpu().registers()[25U] == 0x1EU);

    // UserRow verification
    CHECK(machine->cpu().registers()[26U] == 0x5AU);

    // Reset preserves SigRow and UserRow, resets ClkCtrl and PortMux
    machine->reset();
    CHECK(machine->clk_ctrl()->cpu_frequency_hz() == 4'000'000U);
    CHECK(!machine->clk_ctrl()->pll_ready());
    CHECK(machine->port_mux()->read(0x05E1U) == 0U);
    CHECK(machine->sig_row()->read(0x1100U) == 0x1EU);
    CHECK(machine->user_row()->read(0x1080U) == 0x5AU);
}

TEST_CASE("Wave O: AVR-EB Machine wires Ex ClkCtrl (0x65 status), WEX <-> TCE0, SigRow, and UserRow") {
    auto machine = Machine::create_for_device("avr16eb28");
    REQUIRE(machine != nullptr);

    REQUIRE(machine->clk_ctrl() != nullptr);
    REQUIRE(machine->port_mux() != nullptr);
    REQUIRE(machine->sig_row() != nullptr);
    REQUIRE(machine->user_row() != nullptr);

    auto tces = machine->peripherals_of_type<Tce>();
    auto wexs = machine->peripherals_of_type<Wex>();
    REQUIRE(tces.size() == 1U);
    REQUIRE(wexs.size() == 1U);
    CHECK(tces[0]->wex() == wexs[0]);

    std::vector<u16> prog;
    // Enable OSCHF = 16 MHz (FRQSEL = 0x07) and PLL = 2x (32 MHz)
    emit_ccp_sts(prog, 0x34U, 0x0068U, static_cast<u8>(0x07U << ClkCtrl::OSCHF_FRQSEL_SHIFT));
    emit_ccp_sts(prog, 0x34U, 0x0070U, 0x01U);
    // Read AVR-EB MCLKSTATUS at 0x0065
    emit_lds(prog, 17U, 0x0065U);

    // Route TCE0 to port index 2 via TCEROUTEA (0x05E7)
    prog.push_back(encode_ldi(16U, 0x02U));
    emit_sts(prog, 0x05E7U, 16U);

    // Configure WEX0: CTRL=0x01 (ch0 DT enable), DTBOTHBUF=3, PGVBUF=0x02, PGM=0x02
    prog.push_back(encode_ldi(16U, 0x01U)); emit_sts(prog, 0x0A80U, 16U);
    prog.push_back(encode_ldi(16U, 0x03U)); emit_sts(prog, 0x0A84U, 16U);
    prog.push_back(encode_ldi(16U, 0x02U)); emit_sts(prog, 0x0A8AU, 16U);
    prog.push_back(encode_ldi(16U, 0x02U)); emit_sts(prog, 0x0A88U, 16U);

    // Trigger TCE0 UPDATE command via CTRLESET (0x0A05 = 0x04 -> CMD=1 in bits [3:2])
    prog.push_back(encode_ldi(16U, 0x04U));
    emit_sts(prog, 0x0A05U, 16U);

    // Read back WEX0 DTBOTH (0x0A81) and PGV (0x0A89)
    emit_lds(prog, 18U, 0x0A81U);
    emit_lds(prog, 19U, 0x0A89U);

    // Enable TCE0 WO1 (CTRLB = 0x20) so WEX pattern override drives pin
    prog.push_back(encode_ldi(16U, 0x20U));
    emit_sts(prog, 0x0A01U, 16U);

    // Read SigRow at 0x1080 and write/read UserRow at 0x1200
    emit_lds(prog, 20U, 0x1080U);
    emit_lds(prog, 21U, 0x1081U);
    emit_lds(prog, 22U, 0x1082U);
    prog.push_back(encode_ldi(16U, 0xC3U));
    emit_sts(prog, 0x1200U, 16U);
    emit_lds(prog, 23U, 0x1200U);

    run_program(*machine, prog);

    CHECK(machine->clk_ctrl()->cpu_frequency_hz() == 16'000'000U);
    CHECK(machine->clk_ctrl()->pll_frequency_hz() == 32'000'000U);
    CHECK((machine->cpu().registers()[17U] & ClkCtrl::OSCHFS_MASK) != 0U);
    CHECK((machine->cpu().registers()[17U] & ClkCtrl::PLLS_MASK) != 0U);

    // WEX latched buffered values on TCE0 UPDATE
    CHECK(machine->cpu().registers()[18U] == 0x03U);
    CHECK(machine->cpu().registers()[19U] == 0x02U);
    CHECK(wexs[0]->get_output_level(1U, false) == true);

    // TCE0 WO1 routed via TCEROUTEA to port 2, pin 1, driven high by WEX PGM/PGV
    CHECK(machine->pin_mux().get_state(2U, 1U).owner == PinOwner::timer);
    CHECK(machine->pin_mux().get_state(2U, 1U).drive_level == true);

    // SigRow / UserRow on AVR-EB
    CHECK(machine->cpu().registers()[20U] == 0x1EU);
    CHECK(machine->cpu().registers()[21U] == 0x94U);
    CHECK(machine->cpu().registers()[22U] == 0x3FU);
    CHECK(machine->cpu().registers()[23U] == 0xC3U);

    machine->reset();
    CHECK(machine->user_row()->read(0x1200U) == 0xC3U);
    CHECK(machine->sig_row()->read(0x1080U) == 0x1EU);
    CHECK(wexs[0]->dt_both() == 0U);
}

TEST_CASE("Wave O: XMEGA Machine wires HIRESC/HIRESD to TC0/TC1 with 4x tick multiplier") {
    auto machine = Machine::create_for_device("atxmega128a1u");
    REQUIRE(machine != nullptr);

    auto hires_list = machine->peripherals_of_type<Hires>();
    REQUIRE(hires_list.size() == 2U);

    auto tcs = machine->peripherals_of_type<Tc>();
    REQUIRE(tcs.size() >= 2U);
    CHECK(tcs[0]->hires() == hires_list[0]);
    CHECK(tcs[0]->resolution_multiplier() == 1U);

    // Configure TCC0 (0x0800) with CLKSEL=DIV1 (0x01) via real CPU instructions
    std::vector<u16> prog;
    prog.push_back(encode_ldi(16U, 0x01U));
    emit_sts(prog, 0x0800U, 16U); // TCC0.CTRLA = DIV1
    run_program(*machine, prog);

    const u16 cnt_start_1x = static_cast<u16>(tcs[0]->read(0x0820U) | (static_cast<u16>(tcs[0]->read(0x0821U)) << 8U));
    tcs[0]->tick(10U);
    const u16 cnt_end_1x = static_cast<u16>(tcs[0]->read(0x0820U) | (static_cast<u16>(tcs[0]->read(0x0821U)) << 8U));
    CHECK((cnt_end_1x - cnt_start_1x) == 10U);

    // Enable HIRESC.HREN0 (0x0890 = 0x01) via real CPU instructions
    std::vector<u16> prog_hires;
    prog_hires.push_back(encode_ldi(16U, Hires::HREN0_MASK));
    emit_sts(prog_hires, 0x0890U, 16U);
    emit_lds(prog_hires, 17U, 0x0890U);
    run_program(*machine, prog_hires);

    CHECK(machine->cpu().registers()[17U] == Hires::HREN0_MASK);
    CHECK(tcs[0]->resolution_multiplier() == 4U);

    const u16 cnt_start_4x = static_cast<u16>(tcs[0]->read(0x0820U) | (static_cast<u16>(tcs[0]->read(0x0821U)) << 8U));
    tcs[0]->tick(10U);
    const u16 cnt_end_4x = static_cast<u16>(tcs[0]->read(0x0820U) | (static_cast<u16>(tcs[0]->read(0x0821U)) << 8U));
    CHECK((cnt_end_4x - cnt_start_4x) == 40U);

    // Reset restores 1x resolution
    machine->reset();
    CHECK(tcs[0]->resolution_multiplier() == 1U);
    CHECK(hires_list[0]->read(0x0890U) == 0U);
}
