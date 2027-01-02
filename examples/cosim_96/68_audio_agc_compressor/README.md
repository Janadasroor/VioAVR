# 68 — Closed-Loop Audio AGC / Dynamic Range Compressor

VioAVR + VioMATRIXC closed-loop co-simulation of an **audio automatic gain control (AGC)** compressor regulating a **1 kHz** signal to ~**1.0 Vpk (0.707 Vrms)** across a **4× (+12 dB)** input amplitude jump (`0.5 → 2.0 Vpk`) on an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Timer1 50 kHz PWM (`PB1`/`OC1A`, `do9`), `ADC0` envelope detector sampling (`ch16`), and asymmetric attack/release gain loop.
- `circuit.cir` — Stepped 1 kHz audio source, RC-filtered `V_ctrl`, linear VCA (`B_vca`), precision full-wave envelope detector, and quiet/loud RMS compression measurements.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
