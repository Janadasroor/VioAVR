#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../../.." && pwd)"

VMX_DIR="${VMX_DIR:-}"
AVR_COSIM_LIB="${AVR_COSIM_LIB:-$ROOT_DIR/build/cosim/libavr_cosim.so}"
WORK_DIR="${WORK_DIR:-$(mktemp -d)}"
trap 'rm -rf "$WORK_DIR"' EXIT

if [[ -z "$VMX_DIR" ]]; then
    echo "ERROR: Set VMX_DIR to an extracted VioMATRIXC >= v1.0.2 directory (containing include/, lib/, cm/)." >&2
    exit 2
fi
if [[ ! -f "$AVR_COSIM_LIB" ]]; then
    echo "ERROR: libavr_cosim.so not found at $AVR_COSIM_LIB (build target avr_cosim or set AVR_COSIM_LIB)." >&2
    exit 2
fi

mkdir -p "$WORK_DIR/hex" "$WORK_DIR/net"

for src in pwm_rc_dac bjt_led_driver button_debounce_led dual_mcu_master dual_mcu_slave_inv; do
    avr-gcc -mmcu=atmega328p -Os "$SCRIPT_DIR/$src.c" -o "$WORK_DIR/$src.elf"
    avr-objcopy -O ihex -R .eeprom "$WORK_DIR/$src.elf" "$WORK_DIR/hex/$src.hex"
done

gcc -O2 -I"$VMX_DIR/include" "$SCRIPT_DIR/run_real_world_tests.c" \
    -L"$VMX_DIR/lib" -Wl,-rpath,"$VMX_DIR/lib" -lngspice -lm \
    -o "$WORK_DIR/run_real_world_tests"

VMX_CM_DIR="$VMX_DIR/cm" "$WORK_DIR/run_real_world_tests" \
    "$AVR_COSIM_LIB" "$WORK_DIR/hex" "$WORK_DIR/net"
