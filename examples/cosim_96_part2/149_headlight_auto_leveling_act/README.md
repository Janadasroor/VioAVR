# 149 — Automotive Dynamic Headlight Auto-Leveling Actuator

Real-world VioAVR + VioMATRIXC co-simulation of an **automotive headlight auto-leveling servo** compensating rear suspension pitch on an **ATmega328P @ 16 MHz**.

## Topology & Control

- **Rear Suspension Sensor (`v_susp`)**: Steps from unladen `2.5 V` (`0..8 ms`) to heavy trunk load `3.8 V` (`8..22 ms`), read on `ADC0` (`PC0`, `channel=16`, `chip=0`)
- **Headlight Reflector Actuator (`v_beam`)**: Starts leveled at `2.5 V` (`IC=2.5`), driven by H-bridge (`PB0` / `do8` = `UP`, `PB1` / `do9` = `DOWN`) integrating `±0.4 mA` into `1 µF` (`±400 V/s`), read on `ADC1` (`PC1`, `channel=17`, `chip=0`)
- **Net Road Beam Angle**: `v_road = v_susp - v_beam` (target `0 V`)
- **Deadband Hysteresis**: Enters `LEVELED` (`PB2` / `do10` HIGH) when `|adc_susp - adc_beam| ≤ 5` (`~24 mV`), exits and resumes slewing when `≥ 12` (`~59 mV`).

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 5u 22m 0 10u uic`)

| Window | `v_susp` | `v_beam` Avg | `v_road` Avg | `LEVELED` Avg |
|---|---:|---:|---:|---:|
| `3m..7.5m` (Unladen) | `2.500 V` | `2.49987 V` | `0.000131 V` | `5.00000 V` |
| `16m..21.5m` (Loaded) | `3.800 V` | `3.77797 V` | `0.022032 V` | `5.00000 V` |

`firmware.hex`: `1225` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
