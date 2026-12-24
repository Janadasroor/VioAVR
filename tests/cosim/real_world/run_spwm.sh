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

echo "=== Stage 1: SPICE-only H-bridge topology verification ==="
VMX_CM_DIR="$VMX_DIR/cm" "$WORK_DIR/run_spwm" \
    "$SCRIPT_DIR/spwm_stage1_spice.cir" "stage1_spice_only" 500 2e-3 6e-3

echo ""
echo "=== Stage 2: ATmega328P + H-bridge co-simulation ==="
avr-gcc -mmcu=atmega328p -Os "$SCRIPT_DIR/spwm_mcu.c" -o "$WORK_DIR/spwm_mcu.elf"
avr-objcopy -O ihex -R .eeprom "$WORK_DIR/spwm_mcu.elf" "$WORK_DIR/spwm_mcu.hex"

DI32=""
DO32=""
for i in $(seq 0 31); do
    DI32="$DI32 di$i"
    DO32="$DO32 do$i"
done

cat > "$WORK_DIR/spwm_stage2_mcu.cir" <<EOF
* Stage 2 (MCU Co-Simulation): ATmega328P Bipolar SPWM -> 24V H-Bridge + LC Filter
* Exact same power stage as Stage 1, with ideal gate drives replaced by VioAVR.

Vbus bus 0 DC 24

* ATmega328P running Timer1 Phase-Correct SPWM (fc=20kHz, f0=500Hz, ma=0.8, DT=1.25us)
A_avr [$DI32] [$DO32] avr_m
.model avr_m d_cosim(simulation="$AVR_COSIM_LIB" sim_args=["atmega328p" "$WORK_DIR/spwm_mcu.hex" "0" "step=1e-6"] delay=1e-9 queue_size=1024)

* Digital-to-analog gate drivers (PB1/OC1A=do9 -> g_ah/g_bl, PB2/OC1B=do10 -> g_al/g_bh)
A_g1 [do9]  [g_a] dac_m
A_g2 [do10] [g_b] dac_m
.model dac_m dac_bridge(out_low=0 out_high=5 out_undef=0 input_load=1e-12 t_rise=50e-9 t_fall=50e-9)

* Voltage-controlled H-bridge switches + freewheeling diodes (identical to Stage 1)
.model SW_MOS SW(Ron=0.1 Roff=1e6 Vt=2.5 Vh=0.2)
.model D_FW   D(Is=1e-9 Rs=0.05 N=1.5)

S_ah bus    node_a g_a 0 SW_MOS
D_ah node_a bus    D_FW

S_al node_a 0      g_b 0 SW_MOS
D_al 0      node_a D_FW

S_bh bus    node_b g_b 0 SW_MOS
D_bh node_b bus    D_FW

S_bl node_b 0      g_a 0 SW_MOS
D_bl 0      node_b D_FW

* Differential LC output filter + resistive load (identical to Stage 1)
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
    "$WORK_DIR/spwm_stage2_mcu.cir" "stage2_mcu_cosim" 500 2e-3 6e-3
