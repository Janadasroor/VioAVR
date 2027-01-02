# 43: 3-Channel Gamma-Corrected RGB LED Color Mixer

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC closed-loop co-simulation of a **3-channel gamma-2.2 corrected RGB LED color mixer with independent 20 mA current stages**.

## Architecture
- **LED Stages (5 V supply)**: Red (`Vf≈2.0 V`, `150 Ω`), Green (`Vf≈3.1 V`, `95 Ω`), Blue (`Vf≈3.2 V`, `90 Ω`), each driven by a low-side switch (`SW`).
- **PWM Channels (62.5 kHz, 8-bit Fast PWM)**: Red = `OC0A` (`PD6`/`do30`), Green = `OC0B` (`PD5`/`do29`), Blue = `OC1A` (`PB1`/`do9`).
- **Firmware (`firmware.c`)**: Reads hue ramp (`0..5 V` over 10 ms) on `ADC0` (`ch16`), generates overlapping R→G→B intensities, and applies a 256-entry `PROGMEM` gamma-2.2 lookup table.

## Files
- `firmware.c` — AVR C gamma-corrected RGB PWM mixer firmware
- `firmware.elf` / `firmware.hex` — Compiled ATmega328P binaries
- `circuit.cir` — SPICE netlist and windowed current measurements (`.tran 2u 10m 0 5u`)
- `.spiceinit` — Relative code-model loader
- `Makefile` — Build and simulation targets

## Build & Run
```bash
make all
make sim
```
