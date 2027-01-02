# 03: +12V to -12V Inverting Buck-Boost Converter

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC closed-loop co-simulation of a **+12 V → -12 V inverting buck-boost converter** with level-shifted inverting feedback.

## Architecture
- **Power Stage**: +12 V input, high-side switch `S1`, 150 µH inductor to GND, Schottky catch diode `D1` to negative rail `vneg`, 100 µF output capacitor with 50 mΩ ESR, 48 Ω load (0.25 A, 3 W).
- **Sensing**: Behavioral inverting amplifier `Vfb = min(4.95, max(0, -V(vneg)/5.0))` maps -12.0 V to +2.40 V for `avr_adc_bridge(channel=16 chip=0)`.
- **Firmware (`firmware.c`)**: Timer1 Fast PWM on `PB1` (`OC1A`) at 40 kHz (`ICR1=399`), ADC0 sampling, soft-start ramp, and fixed-point PI controller with anti-windup and duty clamp (`5%..70%`).

## Files
- `firmware.c` — AVR C control firmware
- `firmware.elf` / `firmware.hex` — Compiled ATmega328P binaries
- `circuit.cir` — SPICE netlist and transient measurement script (`.tran 1u 8m 0 2u`)
- `.spiceinit` — Code-model loader (relative paths)
- `Makefile` — Build and simulation targets

## Build & Run
```bash
make all
make sim
```
