# 92 — Charge-Balanced Biphasic TENS Biomedical Nerve Stimulator

VioAVR + VioMATRIXC co-simulation of a **24 V charge-balanced biphasic TENS stimulator** driving a **Randles skin-electrode RC model** (`500 Ω + (2 kΩ || 100 nF)`) on an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Non-overlapping symmetric biphasic pulse train (`PB0`/`do8` anodic `+24 V` 200 us → 50 us interphase gap → `PB1`/`do9` cathodic `-24 V` 200 us → 1550 us rest, 2.0 ms period).
- `circuit.cir` — 24 V compliance H-bridge, break-before-make switch legs, Randles tissue model, and peak/DC charge-balance measurements over `2–8 ms`.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
