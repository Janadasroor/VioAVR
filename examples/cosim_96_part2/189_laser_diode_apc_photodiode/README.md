# 189 — Laser Diode Automatic Power Control (APC) Driver

Real-world VioAVR + VioMATRIXC co-simulation of a **closed-loop laser diode automatic power control (APC) driver** compensating a `30%` thermal slope-efficiency drop on an **ATmega328P @ 16 MHz**.

## Topology & Control

- **PWM Current-Source Driver**: Timer1 `OC1A` (`PB1` / `do9`, `62.5 kHz` Fast PWM) → 2nd-order RC filter (`2 × (1 kΩ, 470 nF)`, `f_c ≈ 339 Hz`) → `v_ctl` (`0..5 V`) → voltage-controlled laser current source (`I_ld = 20 mA/V × v_ctl`) driving `D_ld`
- **Thermal Drift Model**: Threshold `I_th = 10 mA`; monitor photodiode + TIA sensitivity drops `30%` at `t = 10 ms`:
  - Nominal (`t < 10 ms`): `50 V/A` (`2.50 V = 5.0 mW` at `60.0 mA`)
  - Drifted (`t ≥ 10 ms`): `35 V/A` (`2.50 V = 5.0 mW` at `81.4 mA`)
- **PI APC Loop**: Free-running `ADC0` (`PC0`, `channel=16`, `chip=0`) runs fixed-point PI (`KP_Q8 = 16`, `KI_Q8 = 4`, conditional anti-windup) to hold `v_opt` at `2.50 V` (`512` counts).

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 5u 22m 0 10u uic`)

| Window | State | `v_opt` Avg (`2.50 V` target) | `I_ld` Avg |
|---|---|---:|---:|
| `5m..9.5m` | Nominal | `2.46161 V` | `59.23 mA` |
| `16m..21.5m` | After `-30%` thermal drift | `2.51874 V` | `81.96 mA` |

PI loop automatically boosts laser drive current from **`59.23 mA` → `81.96 mA`** (`+38.4%`) to keep optical power within **`< 1.6%`** of `5.0 mW`.

`firmware.hex`: `1355` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
