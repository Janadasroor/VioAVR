# Example 127: Precision Voice-Coil Linear Actuator Position Servo

Bidirectional 12V H-bridge voice-coil actuator (HDD head / autofocus lens) PID position servo co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **Power Stage**: 12 V bidirectional H-bridge driven by Timer1 Mode 14 Fast PWM (`ICR1 = 399`, prescaler = 8 → `5 kHz` sign-magnitude drive):
  - `PB1` (`OC1A` / `do9`): `FWD` leg
  - `PB2` (`OC1B` / `do10`): `REV` leg
- **Voice-Coil Motor Model**:
  - Electrical: `R = 4.0 Ω`, `L = 400 µH`, back-EMF (`0.002 * v(vel)`)
  - Mechanical: 2nd-order spring-mass-damper (`m = 2e-6`, `b = 1.4e-3`, `k = 1.0`), optical position readout `v_pos = 2.5 + x` clamped to `[0, 5 V]`
- **Feedback & Control**:
  - `ADC0` (`PC0`, `channel=16`): optical position feedback `v_pos`
  - `ADC1` (`PC1`, `channel=17`): target command `v_cmd` (`1.5 V` during `0..10 ms`, `3.5 V` during `10..22 ms`)
  - Fixed-point Q8 PID controller (`KP = 4.0`, `KI = 0.094`, `KD = 25.0`) with derivative-on-measurement (no step kick) and conditional-integration anti-windup

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics

| Step | Target | Settled Window | `v_pos` AVG | Peak | Overshoot |
| --- | --- | --- | --- | --- | --- |
| Step 1 (`2.5 → 1.5 V`) | 1.50 V | `6m..9.5m` | **1.510 V** | 1.427 V min | **0.073 V** (7.3%) |
| Step 2 (`1.5 → 3.5 V`) | 3.50 V | `17m..21.5m` | **3.470 V** | 3.536 V max | **0.036 V** (1.8%) |
