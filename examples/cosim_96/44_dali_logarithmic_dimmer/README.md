# 44 — IEC 62386 DALI-Curve Logarithmic LED Dimmer

VioAVR + VioMATRIXC co-simulation of an **IEC 62386 DALI logarithmic LED dimmer** (`duty ~ 10^((x-1)*3)`) mapping a stepped linear `0..5 V` command on `ADC0` onto **10-bit Fast PWM** (`PB1`/`OC1A`, 15.625 kHz) driving a 12 V LED string and RC-filtered brightness monitor on an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Linearly interpolated 33-entry 16-bit DALI LUT driving Timer1 Mode 7 (`TOP = 1023`).
- `circuit.cir` — Stepped `1.25 → 2.50 → 3.75 → 4.75 V` command (`2.5 ms`/step), 3-LED string + `15 Ω` limiting resistor, low-side MOSFET switch, RC brightness filter (`10k/47n`), and per-step current/voltage measurements.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
