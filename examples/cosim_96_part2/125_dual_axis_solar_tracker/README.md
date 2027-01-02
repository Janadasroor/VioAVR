# 125 — Closed-Loop Solar Azimuth Tracker (Dual-LDR Differential Bridge)

Real-world VioAVR + VioMATRIXC co-simulation of a **closed-loop solar azimuth tracker** controlled by an **ATmega328P @ 16 MHz** driving an H-bridge slew actuator with deadband hysteresis.

## Topology & Control

- **Sun Reference (`v_sun`)**: Steps from `1.5 V` (`0..10 ms`) to `3.5 V` (`10..24 ms`)
- **Panel Actuator (`v_panel`)**: Starts at `2.5 V` (`IC=2.5`) and integrates H-bridge drive (`±0.4 mA` into `1 µF` → `±400 V/s`):
  - `PB0` (`do8`): `CW` slew drive
  - `PB1` (`do9`): `CCW` slew drive
  - `PB2` (`do10`): `LOCKED` indicator
- **Dual-LDR Bridge**:
  - `v_east = 2.5 + (v_sun - v_panel)` → `ADC0` (`PC0`, `channel=16`, `chip=0`)
  - `v_west = 2.5 - (v_sun - v_panel)` → `ADC1` (`PC1`, `channel=17`, `chip=0`)
- **Deadband Hysteresis**: Enters `LOCKED` when `|adc_east - adc_west| ≤ 8` (`~19.5 mV`), exits and resumes slewing when `≥ 20` (`~49 mV`).

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 5u 24m 0 10u uic`)

| Window | `v_sun` | `v_panel` Avg | `LOCKED` Avg |
|---|---:|---:|---:|
| `6m..9.5m` | `1.500 V` | `1.50532 V` | `5.00000 V` |
| `18m..23.5m` | `3.500 V` | `3.50351 V` | `5.00000 V` |

`firmware.hex`: `1225` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
