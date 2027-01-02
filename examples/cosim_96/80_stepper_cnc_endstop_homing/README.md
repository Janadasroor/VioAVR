# 80: CNC Axis Stepper Homing Sequence with Limit-Switch Endstop & Back-Off Zeroing

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **Linear Axis Plant**: Behavioral integrator node `x` starting at `3.0 V` (`30 mm`), stepped at `5 kHz` (`±0.12 V/step`) by `PB0` (`STEP` / `do8`) and `PB1` (`DIR` / `do9`: `0` = negative seek, `1` = positive back-off).
- **Endstop Switch**: Normally-open `SW_ENDSTOP` closes when `x ≤ 0.5 V`, pulling `PD2` (`di26`) LOW via `adc_bridge`.
- **Homing State Machine (`firmware.c`)**:
  1. **Seek Home**: `DIR = 0`, step negative until `PD2` triggers LOW.
  2. **Back-Off**: `DIR = 1`, step positive until `PD2` releases HIGH.
  3. **Margin**: `DIR = 1`, add `5` clearance steps.
  4. **Done**: stop stepping and assert `HOMED_OK` on `PB2` (`do10`).

## Build & Run
```bash
make all
make sim
```
