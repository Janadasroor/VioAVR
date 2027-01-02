# 165 — 40 kHz Ultrasonic Cleaner Auto-Resonance Driver

Real-world VioAVR + VioMATRIXC co-simulation of an **auto-resonance frequency-tracking ultrasonic cleaning tank driver** on an **ATmega328P @ 16 MHz**.

## Topology & Control

- **Half-Bridge**: `24 V` DC supply (`V_bus`), `S_hs` driven by `PB1` (`OC1A` / `do9`), `S_ls` driven by `PB2` (`OC1B` / `do10`) in complementary Timer1 Mode 10 (Phase-Correct PWM) with deadtime
- **Resonant Transducer**: Series RLC (`L_s = 1.58 mH`, `C_s = 10 nF`, `R_s = 12 Ω`, `f0 = 40.04 kHz`, `Q ≈ 33.1`)
- **Current Envelope**: `V_sense` → full-wave rectifier (`3.0 V/A`) → diode envelope detector (`100 nF || 2.2 kΩ`) → `ADC0` (`PC0`, `channel=16`, `chip=0`)
- **Sweep & Lock**: Timer0 CTC `200 µs` tick sweeps `ICR1` from `176` (`45.45 kHz`) to `228` (`35.09 kHz`) in steps of `2` (~`0..5.4 ms`), tracks the peak ADC reading, then locks `ICR1` to the resonant peak and asserts `RES_LOCK` (`PB0` / `do8` HIGH).

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 1u 12m 0 2u uic`)

| Window | State | `i(V_sense)` RMS | `RES_LOCK` (`PB0`) |
|---|---|---:|---:|
| `0.5m..2m` | Off-resonance sweep | `0.154711 A` | `0.00000 V` |
| `8m..12m` | Locked resonance | `0.54974 A` (`pk = 0.790145 A`) | `5.00000 V` |

**`3.55×`** RMS current increase (**`12.6×`** acoustic power gain `I²R`) upon resonance lock.

`firmware.hex`: `1417` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
