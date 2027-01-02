# Example 144: Digital Goertzel / IIR Bandpass Tone Detector (1.0 kHz Signal Discrimination)

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **Audio Input (`v_in` -> `ADC0`, `channel=16`)**: Centered at `2.5 V` (`±1.5 Vpk` amplitude); plays an out-of-band `300 Hz` tone during `0–10 ms` and switches to the target `1.0 kHz` tone during `10–20 ms`.
- **Sample Clock & PWM (`Timer1` Mode 10, `TOP = 250`, prescaler `8` -> `4.000 kHz`)**:
  - Triggers exact `250 us` ADC0 sampling via `TIMER1_OVF_vect`.
  - Outputs detected tone magnitude PWM on `PB1` (`OC1A`/`do9`, `MAG_OUT`), RC-filtered (`2k / 0.5 uF`, `tau = 1.0 ms`).
- **Multiplier-Free `fs/4` Goertzel / Quadrature Filter**:
  - At `f_0 = f_s / 4 = 1.0 kHz`, `cos[n] = {+1, 0, -1, 0}` and `sin[n] = {0, +1, 0, -1}`.
  - Slides over `N = 16` samples (`4.0 ms` = 4 exact cycles of `1.0 kHz`) and estimates vector magnitude via fast alpha-max + beta-min approximation.
  - Asserts `TONE_DET` (`PB0`/`do8`) with hysteresis (`ON >= 1100`, `OFF < 800`).

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 5u 20m 0 10u uic`)

| Window | Tone | `TONE_DET` (`PB0`) | `MAG_OUT` (`PB1` filtered) |
| --- | --- | --- | --- |
| Out-of-Band (`4.0–9.5 ms`) | `300 Hz` | `0.00 V` | `0.29 V` |
| In-Band (`14.0–19.5 ms`) | `1.0 kHz` | `5.00 V` | `4.15 V` (`14.4×` / `+23.2 dB`) |
