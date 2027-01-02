# Example 120: DDS Function Generator (Mode-Switched Sine, Triangle & Sawtooth via 6-Bit R-2R Ladder)

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **DDS Engine**: Timer1 CTC Mode 4 (`OCR1A = 399`, prescaler = 1) generates a `40.0 kHz` sample interrupt. A 16-bit phase accumulator (`PHASE_INC = 819`) synthesizes a `499.88 Hz` waveform; the top 6 bits index a 64-entry sine LUT, symmetric triangle formula, or linear sawtooth ramp.
- **Mode Selection (`ADC0`, `channel=16`)**:
  - `0.5 V` (`0–6 ms`, `ADC < 307`): **Sine**
  - `2.5 V` (`6–12 ms`, `307 <= ADC < 717`): **Triangle**
  - `4.5 V` (`12–18 ms`, `ADC >= 717`): **Sawtooth**
- **DAC & Reconstruction Filter**: `PB0..PB5` (`do8..do13`) drive a 6-bit R-2R resistor ladder (`R = 10k`, `2R = 20k`, `R_th = 10k`), followed by a buffered 2nd-order RC low-pass filter (`fc ≈ 4.82 kHz` per stage: `3.3 nF` at the ladder output, unity-gain buffer, `1k / 33 nF`) producing `v_wave`.

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 2u 18m 0 4u uic`)

| Window | Waveform | `Vpp` | `Vavg` | `Vrms` |
| --- | --- | --- | --- | --- |
| `2.0–5.8 ms` | Sine (`0.5 V` mode) | `4.87 V` | `2.55 V` | `3.08 V` |
| `8.0–11.8 ms` | Triangle (`2.5 V` mode) | `4.66 V` | `2.49 V` | `2.87 V` |
| `14.0–17.8 ms` | Sawtooth (`4.5 V` mode) | `4.43 V` | `2.38 V` | `2.71 V` |
