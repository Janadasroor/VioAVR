# 76 — Proportional Hydraulic Valve Current Controller with Anti-Stiction Dither

VioAVR + VioMATRIXC closed-loop co-simulation of a **24 V proportional hydraulic valve** (`L = 30 mH`, `R = 16 Ω`) regulated to **0.75 A** with a superimposed **500 Hz ±10% anti-stiction dither** on an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Timer1 25 kHz Fast PWM (`PB1`/`OC1A`, `do9`), `ADC0` shunt current feedback (`ch16`), `ADC1` setpoint (`ch17`), and PI controller with 500 Hz ±10% dither modulation.
- `circuit.cir` — 24 V supply, solenoid coil (`30 mH`, `16 Ω`), freewheel diode, low-side MOSFET switch, `1 Ω` shunt, and average/ripple measurements over `6–14 ms`.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
