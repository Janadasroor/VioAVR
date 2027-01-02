# 57 — Wheatstone Bridge Load-Cell Instrumentation Amp & Digital Scale

VioAVR + VioMATRIXC co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **Bridge & In-Amp**: 5 V excited 1 kΩ Wheatstone strain-gauge bridge with quarter-bridge resistance shift (`dR = 0.8 Ω` zero offset @ `0–3 ms`, `7.2 Ω` @ `3–7 ms` / `2.5 kg`, `13.6 Ω` @ `7–12 ms` / `5.0 kg`) into a `G = 200`, `V_ref = 0.50 V` instrumentation amplifier (`0.70–3.92 V`).
- **Firmware**:
  - Auto-tare during `0..2 ms` using 16-sample averaging on `ADC0` (`ch16`).
  - Calibrated RC-filtered Timer1 62.5 kHz PWM DAC on `PB1` (`do9`, `0.5 V/kg`: `0.00 V` @ 0 kg, `1.25 V` @ 2.5 kg, `2.50 V` @ 5.0 kg).
  - `OVERLOAD` flag on `PB0` (`do8`, HIGH when weight > `4.5 kg`).

## Build & Run
```bash
make all
make sim
```
