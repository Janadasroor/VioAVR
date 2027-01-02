# Example 191: 2-Series Supercapacitor Stack Active Inductive Balancer

Active inductive charge-shuttle balancer equalizing an imbalanced 2S supercapacitor stack (`2.6 V / 1.4 V` → balanced `2.0 V / 2.0 V`), co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **Supercapacitor Stack**:
  - `C_top = 220 µF` (`ic = 2.6 V`), `C_bot = 220 µF` (`ic = 1.4 V`), total `4.0 V` (`1.20 V` initial imbalance).
- **Active Shuttle Stage**:
  - Complementary half-bridge: `SW_TOP` (`PB1 / OC1A / do9`) and `SW_BOT` (`PB2 / OC1B / do10`) with parallel body diodes `D_top` / `D_bot`.
  - Timer1 Mode 10 phase-correct PWM (`ICR1 = 400` → `20.0 kHz`, `1.0 µs` dead-time).
  - Charge-shuttle inductor `L_bal = 100 µH` (`DCR = 0.1 Ω`) between `v_mid` and `sw_node`.
- **Sensing & Firmware (`atmega328p` @ 16 MHz)**:
  - `ADC0` (`PC0`, `channel=16`): `V_mid`.
  - `ADC1` (`PC1`, `channel=17`): `V_top`.
  - Shuttles energy from top to bottom cell until `|V_top_cell - V_bot_cell| ≤ 20` ADC counts (`~0.10 V`, spec `< 0.15 V`), then disconnects Timer1 PWM outputs and asserts `BAL_DONE` on `PB0` (`do8`).

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics

| State | `V_top_cell` | `V_bot_cell` | Imbalance | `BAL_DONE` |
| --- | --- | --- | --- | --- |
| Initial (`0..40 µs`) | 2.600 V | 1.397 V | **1.203 V** | 0.00 V |
| Final (`10m..14m`) | **2.060 V** | **2.040 V** | **0.020 V** (-98.3%) | **5.00 V** |
