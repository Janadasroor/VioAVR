#!/usr/bin/env bash
set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$DIR"

AVR_GCC="${AVR_GCC:-/usr/bin/avr-gcc}"
AVR_OBJCOPY="${AVR_OBJCOPY:-/usr/bin/avr-objcopy}"
AVR_SIZE="${AVR_SIZE:-/usr/bin/avr-size}"

TARGETS=(
    "atmega2560:atmega2560_xmem_elpm_eeprom"
    "atxmega128a1u:atxmega128a1u_dma_ebi_hires_awex_dac_ac"
    "atmega32u4:atmega32u4_usb_pll_timer4_mem"
    "at90can128:at90can128_can_twi_wdt_mem"
    "atmega169p:atmega169p_lcd_usi_pcint_mem"
    "at90pwm316:at90pwm316_psc_dac_amp_ac_eusart_mem"
    "atmega32m1:atmega32m1_lin_can_dac_mem"
)

echo "=== Compiling GCC Firmware Suite ==="
printf "%-15s %-42s %8s %8s %8s %8s\n" "MCU" "TARGET" "TEXT" "DATA" "BSS" "DEC"
for entry in "${TARGETS[@]}"; do
    mcu="${entry%%:*}"
    name="${entry##*:}"
    src="${name}.c"
    elf="${name}.elf"
    hex="${name}.hex"

    "$AVR_GCC" -mmcu="$mcu" -Os -Wall -Wextra -DF_CPU=16000000UL -o "$elf" "$src"
    "$AVR_OBJCOPY" -O ihex -R .eeprom "$elf" "$hex"

    read -r text data bss dec _ < <("$AVR_SIZE" "$elf" | tail -n 1)
    printf "%-15s %-42s %8s %8s %8s %8s\n" "$mcu" "$name" "$text" "$data" "$bss" "$dec"
done
echo "=== Done ==="
