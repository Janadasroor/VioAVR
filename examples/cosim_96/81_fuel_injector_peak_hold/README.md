# 81 — Automotive Fuel Injector Peak-and-Hold Driver

VioAVR + VioMATRIXC closed-loop co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **Solenoid Load**: 14 V battery → `2.5 Ω / 3 mH` low-impedance injector coil → low-side `SW_MOS` (`PB1` / `do9`) → `0.25 Ω` sense shunt (`1.0 V` @ 4.0 A).
- **Flyback Clamp**: 45 V active Zener clamp (`D_Z45`) across the switch for rapid turn-off decay.
- **Control**:
  - `PD2` (`di26`): injection trigger pulse (`1–7 ms`).
  - `ADC0` (`ch16`): `0.25 Ω` shunt feedback. Drives 100% ON until `I_inj ≥ 3.8 A` (peak opening), then hysteretically regulates `I_inj ≈ 1.0 A` (hold, indicated on `PB0` / `do8`) until `PD2` falls at `7 ms`.

## Build & Run
```bash
make all
make sim
```
