# 96: Piezoelectric Vibration Energy Harvester with Parallel-SSHI

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **Piezo Generator**: `500 Hz`, `5 mA` peak current source in parallel with `C_p = 200 nF`, driving a full-wave Schottky bridge rectifier into `C_store = 22 µF` and `R_load = 2 kΩ`.
- **Parallel-SSHI Branch**: `L_sshi = 500 µH` (`R_sshi = 2 Ω`) + `SW_SSHI` driven by `PB0` (`do8`).
- **Firmware (`firmware.c`)**: `INT0` (`PD2` / `di26`) triggers on every displacement extremum (both edges of the `I_piezo` zero-crossing sync, every `1.0 ms`) and fires a `31 µs` half-resonant pulse (`π√(L_sshi·C_p) ≈ 31.4 µs`) to invert `V_piezo` and boost harvested power.

## Build & Run
```bash
make all
make sim
```
