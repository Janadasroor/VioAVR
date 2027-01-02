# 117 — Auto-Ranging Programmable Gain Amplifier (PGA 1x / 4x / 16x)

Real-world VioAVR + VioMATRIXC co-simulation of a **switched-feedback auto-ranging PGA** controlled by an **ATmega328P @ 16 MHz** with fast clipping prevention.

## Topology & Control

- **Input**: 1 kHz AC sensor signal centered at `2.5 V` virtual ground, stepping across 3 decades:
  - `0..6 ms`: `50 mVpk`
  - `6..12 ms`: `250 mVpk`
  - `12..18 ms`: `1.2 Vpk`
- **PGA Stage**: Behavioral rail-to-rail op-amp (`A_OL = 1000`, dominant pole `100 Ω / 10 nF`, clamped `0.05..4.95 V`) with `R_g = 1 kΩ` and three analog switches (`SW_AN`):
  - `G_16` (`PB0` / `do8`): `R_f16 = 15 kΩ` → `16×` gain
  - `G_4` (`PB1` / `do9`): `R_f4 = 3 kΩ` → `4×` gain
  - `G_1` (`PB2` / `do10`): unity-gain jumper → `1×` gain
- **Firmware**: Free-running `ADC0` (`PC0`, `channel=16`, `chip=0`, prescaler = 32 → ~38.5 kS/s). Deviation `|ADC - 512| ≥ 380` (`~1.85 Vpk`) triggers immediate step-down with a `6`-sample blanking cooldown; a `80`-sample (`~2.08 ms`) peak-hold window steps gain back up if peak `< 80` (`~0.39 Vpk`).

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 5u 18m 0 10u uic`)

| Window | Input | Selected Gain (`G_16 / G_4 / G_1`) | `pga_out` Min..Max | `Vpp` |
|---|---|---|---:|---:|
| `3m..5.5m` | `50 mVpk` | `5 V / 0 V / 0 V` (`16×`) | `1.7149..3.2850 V` | `1.5701 V` |
| `9m..11.5m` | `250 mVpk` | `0 V / 5 V / 0 V` (`4×`) | `1.5044..3.4956 V` | `1.99117 V` |
| `15m..17.5m` | `1.2 Vpk` | `0 V / 0 V / 5 V` (`1×`) | `1.3001..3.6999 V` | `2.39973 V` |

`firmware.hex`: `1372` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
