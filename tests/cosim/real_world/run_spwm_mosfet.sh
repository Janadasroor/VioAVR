#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../../.." && pwd)"

VMX_DIR="${VMX_DIR:-}"
AVR_COSIM_LIB="${AVR_COSIM_LIB:-$ROOT_DIR/build/cosim/libavr_cosim.so}"
WORK_DIR="${WORK_DIR:-$(mktemp -d)}"
trap 'rm -rf "$WORK_DIR"' EXIT

if [[ -z "$VMX_DIR" ]]; then
    echo "ERROR: Set VMX_DIR to an extracted VioMATRIXC >= v1.0.2 directory." >&2
    exit 2
fi
if [[ ! -f "$AVR_COSIM_LIB" ]]; then
    echo "ERROR: libavr_cosim.so not found at $AVR_COSIM_LIB." >&2
    exit 2
fi

gcc -O2 -I"$VMX_DIR/include" "$SCRIPT_DIR/run_spwm.c" \
    -L"$VMX_DIR/lib" -Wl,-rpath,"$VMX_DIR/lib" -lngspice -lm \
    -o "$WORK_DIR/run_spwm"

echo "=== Stage 1: SPICE-only Real-MOSFET H-bridge ==="
VMX_CM_DIR="$VMX_DIR/cm" "$WORK_DIR/run_spwm" \
    "$SCRIPT_DIR/spwm_mosfet_stage1_spice.cir" "mosfet_stage1_spice" 500 2e-3 6e-3

echo ""
echo "=== Stage 2: ATmega328P + Real-MOSFET H-bridge co-simulation ==="
avr-gcc -mmcu=atmega328p -Os "$SCRIPT_DIR/spwm_mcu.c" -o "$WORK_DIR/spwm_mcu.elf"
avr-objcopy -O ihex -R .eeprom "$WORK_DIR/spwm_mcu.elf" "$WORK_DIR/spwm_mcu.hex"

DI32=""
DO32=""
for i in $(seq 0 31); do
    DI32="$DI32 di$i"
    DO32="$DO32 do$i"
done

cat > "$WORK_DIR/spwm_mosfet_stage2_mcu.cir" <<EOF
* Stage 2 (MCU Co-Simulation): ATmega328P -> 24V Real-MOSFET SPWM H-Bridge
* Exact same real MOSFET + 2N2222 level-shifter power stage as Stage 1.

Vbus bus 0 DC 24

* ATmega328P running Timer1 Phase-Correct SPWM (fc=20kHz, f0=500Hz, ma=0.8, DT=1.25us)
A_avr [$DI32] [$DO32] avr_m
.model avr_m d_cosim(simulation="$AVR_COSIM_LIB" sim_args=["atmega328p" "$WORK_DIR/spwm_mcu.hex" "0" "step=1e-6"] delay=1e-9 queue_size=1024)

* Digital-to-analog 5V logic gate outputs (PB1/OC1A=do9, PB2/OC1B=do10)
A_g1 [do9]  [g_a] dac_m
A_g2 [do10] [g_b] dac_m
.model dac_m dac_bridge(out_low=0 out_high=5 out_undef=0 input_load=1e-12 t_rise=50e-9 t_fall=50e-9)

* --- Real device models (identical to Stage 1) ---
.model M_NCH NMOS(Level=1 Vto=1.8 Kp=40 Rd=0.015 Rs=0.008 Rg=2 Lambda=0.01 Cgso=800p Cgdo=200p Cbd=200p)
.model M_PCH PMOS(Level=1 Vto=-3.5 Kp=15 Rd=0.05 Rs=0.03 Rg=3 Lambda=0.01 Cgso=600p Cgdo=180p Cbd=180p)
.model D_BODY D(Is=1e-9 Rs=0.05 N=1.5)
.model Q_LS NPN(Is=14.34f Bf=255.9 Vaf=74.03 Ikf=0.2847 Rb=10 Rc=1 Cjc=7.306p Cje=22.01p)

* --- High-side level shifters (5V logic -> -12V Vgs gate drive on 24V bus) ---
Rb_ah g_a b_ah 1k
Q_ah  c_ah b_ah 0 Q_LS
Rls_a c_ah gate_ah 1k
Rpu_a bus  gate_ah 1k

Rb_bh g_b b_bh 1k
Q_bh  c_bh b_bh 0 Q_LS
Rls_b c_bh gate_bh 1k
Rpu_b bus  gate_bh 1k

* --- Low-side gate resistors ---
Rg_al g_b gate_al 22
Rg_bl g_a gate_bl 22

* --- Real 4-MOSFET H-Bridge (with body diodes) ---
M_ah node_a gate_ah bus bus M_PCH
D_ah node_a bus D_BODY
M_al node_a gate_al 0   0   M_NCH
D_al 0      node_a D_BODY

M_bh node_b gate_bh bus bus M_PCH
D_bh node_b bus D_BODY
M_bl node_b gate_bl 0   0   M_NCH
D_bl 0      node_b D_BODY

* Differential LC output filter + resistive load + symmetric common-mode bleed
L1   node_a lf_a  220u
Rl1  lf_a   out_a 0.2
L2   node_b lf_b  220u
Rl2  lf_b   out_b 0.2
Cf   out_a  out_b 4.7u
Rload out_a out_b 10
Rcm_a out_a 0 100k
Rcm_b out_b 0 100k

.options method=gear reltol=1e-3 vntol=1e-3 abstol=1e-6
.tran 1u 6m 0 2u
.end
EOF

VMX_CM_DIR="$VMX_DIR/cm" "$WORK_DIR/run_spwm" \
    "$WORK_DIR/spwm_mosfet_stage2_mcu.cir" "mosfet_stage2_mcu" 500 2e-3 6e-3
