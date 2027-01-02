# Example 167: VFD DC-Link Dynamic Braking Chopper

Proportional-hysteretic 48V VFD DC-link braking chopper clamping a `5 A` regenerative deceleration pulse via a `6 Ω` dump resistor, co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **DC-Link Stage**:
  - Diode-rectified `48 V` rail (`D_rec`) → `C_dc = 220 µF` (`R_idle = 1 kΩ`).
  - `5.0 A` regenerative current pulse during `t = 4..10 ms` (would drive `V_dc` well past `75 V` unclamped).
  - `6 Ω` braking resistor + `SW_BRK` (`PB1 / OC1A / do9`, Timer1 Mode 14 `5.0 kHz` Fast PWM).
- **Feedback & Control (`atmega328p` @ 16 MHz)**:
  - `190k / 10k` divider (`V_dc / 20`, `54.0 V → 2.70 V → 553` ADC counts) into `ADC0` (`PC0`, `channel=16`).
  - Engages at `54.0 V` (`ADC ≥ 553`), applies proportional PWM duty above `~53.5 V` (`min 30%`, `100%` by `~55.1 V`), releases at `52.5 V` (`ADC ≤ 538`).
  - Asserts `BRAKE_ACT` on `PB0` (`do8`) whenever active.

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics

| Metric | Value | Notes |
| --- | --- | --- |
| `vdc_pre_avg` (`1m..3.5m`) | **47.49 V** | `BRAKE_ACT = 0.00 V` |
| `vdc_reg_avg` (`4.5m..9.8m`) | **54.26 V** | Clamped cleanly at target |
| `vdc_regen_pk` (`4m..10m`) | **59.03 V** | Safely below `75 V` |
| `pbrk_pk` / `pbrk_avg` | **571.3 W** / **264.4 W** | `6 Ω` braking resistor |
| `brk_act_hi` / `brk_act_post` | **5.00 V** / **0.00 V** | Clean engage & release |
