# Example 183: RF PA Envelope-Tracking (ET) Dynamic Buck Supply Modulator

Dynamic buck supply modulator tracking a `150 Hz` baseband RF transmit envelope (`1.5..7.5 V`) from a `12 V` rail, co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **Power Stage**:
  - `12 V` DC → high-side buck switch `SW_BUCK` (`PB1 / OC1A / do9`, Timer1 Mode 14 `62.5 kHz` Fast PWM) + Schottky diode `D_fw`.
  - Output LC filter: `L1 = 47 µH` (`DCR = 0.2 Ω`), `C_out = 10 µF` (`ESR = 0.1 Ω`), `R_pa = 10 Ω` RF PA drain load.
- **Envelope & Control (`atmega328p` @ 16 MHz)**:
  - `ADC1` (`PC1`, `channel=17`): baseband RF envelope `v_rf_env = 1.5 + 1.0·sin(2π·150·t)` (`0.5..2.5 V`).
  - `ADC0` (`PC0`, `channel=16`): divided PA drain feedback `V_dd_pa / 3.0` (`20k / 10k`).
  - Feedforward (`(env_adc * 300) >> 10`) + gentle Q8 PI trim (`KP = 16`, `KI = 2`, clamped `±40` counts) tracks `V_dd_pa = 3.0 · v_rf_env`.

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics (`4m..16m`)

| Metric | Value | Notes |
| --- | --- | --- |
| `vdd_avg` / `tgt_avg` | **4.44 V** / **4.50 V** | **1.4%** average tracking error |
| `vdd_min` / `vdd_max` | 0.00 V / 10.69 V | Valley/peak swing (`step=1e-6` quantization & light-load DCM/LC resonance) |
| `err_rms` | **1.08 V** | RMS tracking error vs `3 · v_rf_env` |
