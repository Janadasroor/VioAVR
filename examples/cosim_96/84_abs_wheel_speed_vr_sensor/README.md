# 84 — Automotive ABS VR Wheel-Speed Sensor & Lock-Up Valve Modulator

VioAVR + VioMATRIXC co-simulation of an **automotive ABS variable-reluctance (VR) wheel-speed sensor** detecting sudden wheel lock-up (`1000 Hz → 200 Hz` at `t = 5 ms`) and firing a hydraulic pressure-release solenoid (`PB0`) and `ABS_ACTIVE` indicator (`PB1`) on an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Timer1 (`2 MHz`, `0.5 us/tick`) + `INT0` rising-edge period measurement (`PD2`/`di26`); asserts `PB0`/`PB1` when period exceeds `2.0 ms` (`< 500 Hz`).
- `circuit.cir` — Phase-continuous behavioral VR tone-ring sine (`1000 Hz` rolling → `200 Hz` lock-up), zero-crossing Schmitt trigger conditioner (`in_low=-0.1`, `in_high=0.1`), and timing/output measurements.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
