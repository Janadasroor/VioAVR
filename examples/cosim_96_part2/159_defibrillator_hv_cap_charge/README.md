# Example 159: AED Defibrillator High-Voltage Capacitor Flyback Charger

High-voltage 12V-to-180V flyback charger with target-voltage stop, hysteretic refresh, and `SHOCK_READY` interlock, co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **Power Stage**:
  - `12 V` battery → `1:10` flyback transformer (`Lp = 20 µH`, `R_lp = 0.05 Ω`, `Ls = 2 mH`, `K = 0.98`) + RC snubber (`22 Ω`, `4.7 nF`).
  - Low-side primary MOSFET `SW_FLY` driven by `PB1` (`OC1A / do9`, Timer1 Mode 14 `50 kHz` Fast PWM, `50%` duty while charging).
  - HV rectifier diode `D_hv` → `C_hv = 4.7 µF` storage capacitor + `R_bleed = 200 kΩ`.
- **Feedback & Control (`atmega328p` @ 16 MHz)**:
  - `590k / 10k` divider (`V_hv / 60`, `180 V → 3.00 V → 614` ADC counts) into `ADC0` (`PC0`, `channel=16`).
  - Halts PWM at `180 V` (`ADC ≥ 614`), asserts `SHOCK_READY` on `PB0` (`do8`), and re-engages PWM below `~177.6 V` (`ADC < 606`) to maintain charge.

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics

| Metric | Value | Notes |
| --- | --- | --- |
| `t_charge_180v` | **1.734 ms** | `0 → 180 V` on `C_hv = 4.7 µF` |
| `t_ready_assert` | **1.750 ms** | `SHOCK_READY` asserted 16 µs after target |
| `vhv_hold_avg` (`10m..14m`) | **178.09 V** | Min `177.58 V`, Max `178.59 V` |
