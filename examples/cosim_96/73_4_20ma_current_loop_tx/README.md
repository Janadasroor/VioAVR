# 73 — Industrial 4–20 mA Current-Loop Transmitter

VioAVR + VioMATRIXC closed-loop co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **Loop Hardware**: 24 V industrial supply → `250 Ω` line+load → voltage-controlled current sink (`6 mA/V`) → `100 Ω` sense shunt (`0.40 V` @ 4 mA, `1.20 V` @ 12 mA, `2.00 V` @ 20 mA).
- **Command & Feedback**:
  - `ADC0` (`ch16`): `100 Ω` shunt voltage feedback.
  - `ADC1` (`ch17`): process variable command stepping `0% → 50% → 100%` at `0 / 4 ms / 8 ms`.
- **Control**: Q8 fixed-point PI regulator driving an RC-filtered Timer1 7.81 kHz Fast PWM DAC on `PB1` (`do9`) with conditional anti-windup. Heartbeat on `PB3`.

## Build & Run
```bash
make all
make sim
```
