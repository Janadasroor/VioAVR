# 25 — 1S Li-Ion 4.2V Buck CC/CV Battery Charger with Pre-Charge

VioAVR + VioMATRIXC closed-loop co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **Power Stage**: 12 V input, Timer1 40 kHz buck PWM on `PB1` (`OC1A`, `do9`), `100 µH` inductor, `0.2 Ω` shunt, Schottky freewheeling diode, `47 µF` output cap.
- **Battery Model**: Scaled 1S Li-Ion cell (`C_batt = 2 mF`, `IC = 3.8 V`, `R_int = 0.15 Ω`) so the CC→CV transition completes within 10 ms.
- **Feedback & Modes**:
  - `ADC0` (`ch16`): `V_batt` directly (`4.20 V` = `860` counts).
  - `ADC1` (`ch17`): `I_chg` via 5× shunt amplifier (`1.0 V/A`, `1.0 A` = `205` counts).
  - Pre-charge (`0.2 A` if `V_batt < 3.0 V`) → CC (`1.0 A`) → CV (`4.20 V`, current tapers).
  - `PB0` (`do8`): CV-mode indicator (`HIGH` in CV mode).

## Build & Run
```bash
make all
make sim
```
