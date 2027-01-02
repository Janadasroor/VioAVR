# 32: Programmable 5V / 9V / 12V USB-PD Variable Output Buck Power Stage

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **Power Stage**: 20 V USB-PD input bus feeding a 50 kHz synchronous buck (`SW_HS` driven by `PB1`/`OC1A`/`do9`, `SW_LS` driven by `PB2`/`OC1B`/`do10` with 125 ns dead-time, catch Schottky diode, `100 uH` inductor, `100 uF` output capacitor, `24 Ω` load).
- **Feedback & PDO Control**:
  - `ADC0` (`PC0`, `channel=16`): `30 kΩ / 10 kΩ` divider (`Vout / 4`).
  - `ADC1` (`PC1`, `channel=17`): PWL profile-select voltage stepping `1.0 V` → `2.5 V` (at `4 ms`) → `4.0 V` (at `8 ms`) commanding **5.0 V**, **9.0 V**, and **12.0 V** PDO profiles.
- **Firmware (`firmware.c`)**: Phase-Correct PWM Mode 10 (`ICR1 = 160`, 50 kHz), interleaved `ADC0`/`ADC1` ISR, smooth reference slewing, feedforward + fixed-point PI regulation with anti-windup.

## Build & Run
```bash
make all
make sim
```
