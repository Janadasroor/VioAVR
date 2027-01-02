# 13: 48V to 12V Phase-Shifted Full-Bridge (PSFB) ZVS Converter

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC closed-loop co-simulation of a **48 V → 12 V Phase-Shifted Full-Bridge (PSFB) ZVS DC-DC converter**.

## Architecture
- **Power Stage**: 48 V DC bus → H-bridge with anti-parallel body diodes → 5 µH series leakage inductor → 2:1 transformer (`Lp=200 µH`, `Ls=50 µH`, `K=0.99`) → full-bridge Schottky rectifier → LC filter (`68 µH`, `100 µF`, 50 mΩ ESR) → 12 Ω load (1 A, 12 W).
- **Sensing**: Resistive divider `Vfb = Vout / 4.0` (12 V → 3.0 V) feeding `avr_adc_bridge(channel=16 chip=0)`.
- **Firmware (`firmware.c`)**: Timer1 CTC mode 12 at 50 kHz (`ICR1=159`), toggling leading leg `PB1` (`do9`) at `TCNT1=0` and phase-shifted lagging leg `PB2` (`do10`) at `TCNT1=OCR1B`. Fixed-point PI loop with soft-start regulates phase overlap duty to hold `Vout = 12 V`.

## Files
- `firmware.c` — AVR C control firmware
- `firmware.elf` / `firmware.hex` — Compiled ATmega328P binaries
- `circuit.cir` — SPICE netlist and transient measurement script (`.tran 1u 8m 0 2u`)
- `.spiceinit` — Relative code-model loader
- `Makefile` — Build and simulation targets

## Build & Run
```bash
make all
make sim
```
