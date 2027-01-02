# 09: 24V DC→50Hz Full-Bridge SPWM Inverter

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of a single-phase 24 V DC to 50 Hz AC full-bridge unipolar SPWM inverter.

## Architecture
- **MCU (`firmware.c`)**: Timer1 in Phase-Correct PWM mode (`ICR1 = 400`, prescaler = 1) generating 20 kHz SPWM on `PB1` (`OC1A` / `do9`, Leg A) and `PB2` (`OC1B` / `do10`, Leg B) from a 400-entry 50 Hz sine LUT (`m = 0.85`).
  - `OCR1A = 200 + s(n)`, `OCR1B = 200 - s(n)` produces 3-level unipolar differential SPWM (`+24 V, 0 V, -24 V`) with an effective 40 kHz ripple frequency.
- **Power Stage (`circuit.cir`)**:
  - 24 V DC bus feeding a 4-switch H-bridge (`SW_MOS` + antiparallel body diodes) with break-before-make gate drive dead time (`Vt = 3.2 V`, `Vh = 0.3 V`).
  - Differential LC filter (`5 mH` + `5 mH` + `10 µF`, `f_c ≈ 503 Hz`) into a `24 Ω` load.

## Build & Simulate
```sh
make
make sim
```
