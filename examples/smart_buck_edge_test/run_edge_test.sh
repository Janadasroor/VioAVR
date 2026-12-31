#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
VMX_DIR="${VMX_DIR:-$ROOT_DIR/../VioMATRIXC}"

cd "$SCRIPT_DIR"

echo "=== 1. Compiling ATmega328P Smart Buck Firmware ==="
avr-gcc -mmcu=atmega328p -Os -Wall -Wextra firmware.c -o firmware.elf
avr-objcopy -O ihex -R .eeprom firmware.elf firmware.hex
avr-size firmware.elf

echo "=== 2. Staging VioAVR & VioMATRIXC Code Models ==="
ln -sf "$ROOT_DIR/build/cosim/libavr_cosim.so" ./libavr_cosim.so
cat > .spiceinit <<EOF
codemodel $VMX_DIR/build-shared/staging/cm/analog.cm
codemodel $VMX_DIR/build-shared/staging/cm/digital.cm
codemodel $VMX_DIR/build-shared/staging/cm/xtradev.cm
codemodel $VMX_DIR/build-shared/staging/cm/xtraevt.cm
codemodel $ROOT_DIR/build/cosim/avr_adc_bridge.cm
EOF

echo "=== 3. Running VioMATRIXC + VioAVR Co-Simulation (16.0 ms) ==="
"$VMX_DIR/build-console/src/ngspice" --batch smart_buck_edge.cir > ngspice_run.log 2>&1

echo "=== 4. Running Edge-Case Assertions ==="
python3 analyze_edge.py
