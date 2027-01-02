# 21: Unipolar 4-Phase Stepper Motor Half-Step Chopper Drive

VioAVR + VioMATRIXC co-simulation example driving a 12 V center-tapped 4-phase unipolar stepper motor (`R = 8 Ω`, `L = 3 mH` per coil) with an ATmega328P (@ 16 MHz).

## Architecture
- **MCU (`firmware.c`)**:
  - 8-state half-step sequence (`A, AB, B, BC, C, CD, D, DA`) on **PB0–PB3 (`do8–do11`)**
  - Steps every **1.0 ms** (10 half-steps in 10 ms)
  - Timer1 CTC generates **20 kHz** current-chopping duty control (70% duty: 35 µs ON / 15 µs OFF)
- **Power Stage (`circuit.cir`)**:
  - 12 V center-tapped supply feeding 4 coils (`R = 8 Ω`, `L = 3 mH`)
  - 4 low-side MOSFET switches (`SW_MOS`) with flyback catch diodes (`D_FLY`) to 12 V

## Build & Run
```bash
make all
make sim
```
