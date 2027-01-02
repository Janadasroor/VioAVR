# 173 — Studio Audio Noise Gate & Squelch

Real-world VioAVR + VioMATRIXC co-simulation of a **hysteretic studio audio noise gate and squelch** on an **ATmega328P @ 16 MHz**.

## Topology & Control

- **Audio Input (`v_in`)**:
  - Background hiss (`0..6 ms`, `14..20 ms`): `50 mVpk @ 5 kHz` (`0.0354 Vrms`)
  - Vocal burst (`6..14 ms`): `1.0 Vpk @ 500 Hz` (`0.7071 Vrms`)
- **Envelope Detector (`v_env`)**: Full-wave rectifier (`2.5× |v_in|`) → diode `D_ENV` → `470 nF || 2.2 kΩ` (`τ_release ≈ 1.03 ms`) → `ADC0` (`PC0`, `channel=16`, `chip=0`)
- **Mute Switch (`S_mute`)**: Series analog switch (`Ron = 10 Ω`, `Roff = 10 MΩ`) into `10 kΩ` load, driven by `GATE_OPEN` (`PB0` / `do8`)
- **Firmware**: Opens immediately when `ADC ≥ 160` (`~0.78 V`), refreshes a `24`-sample (`~0.62 ms`) hold counter while `ADC ≥ 80` (`~0.39 V`), and cleanly mutes once the envelope drops below `80` and hold expires.

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 5u 20m 0 10u uic`)

| Window | Interval | `v_out` RMS | `GATE_OPEN` (`PB0`) |
|---|---|---:|---:|
| `1m..5.5m` | Quiet hiss | `3.53254e-05 V` | `0.00000 V` |
| `8m..13.5m` | Vocal burst | `0.706401 V` | `5.00000 V` |
| `17m..20m` | Post-speech mute | `3.53261e-05 V` | `0.00000 V` |

**`-60 dB`** mute attenuation during quiet intervals and **`86 dB`** vocal-to-muted output separation.

`firmware.hex`: `893` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
