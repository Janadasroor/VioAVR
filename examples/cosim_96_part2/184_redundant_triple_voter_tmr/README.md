# Example 184: Flight-Critical Triple Modular Redundancy (TMR) Analog Sensor Voter

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **Redundant Flight Altitude Sensors**:
  - `S1` (`ADC0`, `channel=16`): `2.52 + 0.5 * sin(2π·200t)`
  - `S2` (`ADC1`, `channel=17`): `2.50 + 0.5 * sin(2π·200t)` for `0–6 ms`, then stuck-high radiation fault at **`4.90 V`** for `t >= 6.0 ms`
  - `S3` (`ADC2`, `channel=18`): `2.48 + 0.5 * sin(2π·200t)`
- **Median Voter & Fault Isolation**:
  - Computes the exact 3-channel median `median3(S1, S2, S3)` every sweep.
  - Flags and latches `S2_FAULT` (`PB0`/`do8`) after 3 consecutive sweeps where `|S2 - V_voted| >= 120` counts (`~0.59 V`), then switches to averaging the healthy `(S1, S3)` pair.
  - Outputs uncorrupted altitude on `PB1` (`OC1A`/`do9`, Timer1 `3.92 kHz` phase-correct PWM) through a `2k / 0.5 uF` RC filter (`v_voted`).

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 5u 14m 0 10u uic`)

| Window / Event | `V_voted` Avg / Max | Reference (`S1` / `S2`) |
| --- | --- | --- |
| Pre-Fault (`2.0–5.5 ms`) | `2.45 V` / `2.96 V` | `S1 avg = 2.34 V` |
| S2 Hard Fault (`8.0–13.5 ms`) | `2.52 V` / `2.98 V` | `S1 avg = 2.48 V`, `S2 = 4.90 V` |
| `S2_FAULT` Trigger | `6.21 ms` | `205 us` after `t = 6.00 ms` fault |
