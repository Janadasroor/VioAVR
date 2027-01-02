# 41 — Closed-Loop Buck Constant-Current High-Power LED Driver

VioAVR + VioMATRIXC closed-loop co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **Power Stage**: 12 V input → Timer1 62.5 kHz Fast PWM (`PB1` / `OC1A` / `do9`) → `SW_MOS` + Schottky freewheeling diode → `100 µH` inductor, `47 µF` output cap.
- **Load**: 2-LED series string (`Vf ≈ 6.4 V` total) in series with a `1.0 Ω` current-sense shunt (`1.0 V/A`).
- **Feedback & Control**:
  - `ADC0` (`ch16`): `I_led` across the `1.0 Ω` shunt.
  - `ADC1` (`ch17`): dimming setpoint stepping from `0.35 V` (`350 mA`) to `0.70 V` (`700 mA`) at `t = 4.0 ms`.
  - Q8 fixed-point PI current controller with conditional anti-windup and heartbeat on `PB3`.

## Build & Run
```bash
make all
make sim
```
