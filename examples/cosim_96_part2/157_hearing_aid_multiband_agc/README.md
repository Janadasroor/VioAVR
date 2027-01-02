# 157 — Digital Hearing Aid Automatic Gain Control (Soft-Knee AGC)

Real-world VioAVR + VioMATRIXC co-simulation of a **soft-knee audio compressor and output limiter** for a digital hearing aid on an **ATmega328P @ 16 MHz**.

## Topology & Control

- **500 Hz Speech Input (`v_in`)**: Quiet whisper `0.2 Vpk` (`0..10 ms`, `0.1414 Vrms`) stepping to loud shout `1.8 Vpk` (`10..22 ms`, `1.2728 Vrms`, `+19.1 dB`)
- **Gain Control (`v_gain`)**: Timer1 `OC1A` (`PB1` / `do9`, `20 kHz` Fast PWM) → 2nd-order RC filter (`2 × (1 kΩ, 470 nF)`, `f_c ≈ 339 Hz`) → `VCA` (`gain = 0.2 + 0.56 * v_gain`, `0.2×..3.0×`)
- **Envelope Detector (`v_env`)**: Full-wave rectifier (`2× |v_ear|`) → fast-attack diode (`D_ENV`) → `1 µF || 2.2 kΩ` (`τ_release = 2.2 ms`) → `ADC0` (`PC0`, `channel=16`, `chip=0`)
- **Asymmetric AGC**: Soft-knee deadband around `ENV_TARGET = 200`, fast proportional attack above `216`, hard limiter above `280`, slow release (`+6` ticks/sample) below `184`.

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 5u 22m 0 10u uic`)

| Interval | `v_in` RMS | `v_gain` Avg | `v_ear` RMS | Effective Gain |
|---|---:|---:|---:|---:|
| Whisper (`4m..9.5m`) | `0.141421 V` | `4.94260 V` | `0.419846 V` | `2.97×` (`+9.5 dB`) |
| Shout (`15m..21.5m`) | `1.27279 V` | `0.272525 V` | `0.466867 V` | `0.37×` (`-8.7 dB`) |

A **`19.1 dB` (`9.0×`)** input jump is compressed to **`0.92 dB` (`1.11×`)** at `v_ear`.

`firmware.hex`: `1086` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
