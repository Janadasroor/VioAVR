# 26: 12V Lead-Acid 3-Stage Bulk/Absorption/Float Charger

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz implementing a 3-stage buck battery charger (40 kHz PWM).

## Overview
- **Power stage (`circuit.cir`)**: 24 V input, high-side buck switch on `PB1` (`do9`), 100 µH inductor, 0.2 Ω shunt, 47 µF output cap, scaled 12 V lead-acid battery (`C_batt=1 mF`, `IC=12.2 V`, `R_int=0.2 Ω`).
- **Sensing**: `V_batt/4` on `ADC0` (`channel=16`), `I_chg` (1 V/A) on `ADC1` (`channel=17`).
- **State machine (`firmware.c`)**: Bulk CC (1.5 A) → Absorption CV (14.4 V until `I_chg < 0.35 A`) → Float CV (13.6 V); `PB0`/`PB2` (`do8`/`do10`) encode active stage.

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
