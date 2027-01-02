# Example 119: Precision Reciprocal Digital Frequency Counter

Reciprocal period-capture frequency counter with a Schmitt trigger front-end and linear 1.0 V/kHz PWM DAC readout, co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **Analog Input**: Phase-continuous sine wave (`2.5 V ± 2.0 V`) switching from `1.0 kHz` (`0..10 ms`) to `2.5 kHz` (`10..20 ms`).
- **Front-End**: Inverting Schmitt trigger comparator (`vt = 2.5 V`, `vh = 0.5 V`, hysteresis `2.0..3.0 V`) feeding `adc_bridge` into `PD2 / INT0` (`di26`).
- **MCU (`atmega328p` @ 16 MHz)**:
  - **Timer1**: Mode 14 Fast PWM (`ICR1 = 399`, prescaler = 8 → `2 MHz` tick, `0.5 µs` resolution, `5 kHz` PWM on `PB1 / OC1A / do9`).
  - **`INT0` ISR**: Combines `ovf_count` + `TCNT1` (with overflow-race handling) for exact period capture between rising edges.
  - **F-to-V PWM DAC**: `1.0 V / kHz` linear readout (`0..5 kHz → 0..5 V`), filtered by `R_filt = 1 kΩ`, `C_filt = 1.0 µF` (`tau = 1.0 ms`).
  - **Threshold Output**: `PB0` (`do8`) asserts `HI_FREQ` high (`5 V`) when measured frequency exceeds `1800 Hz`.

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics

| Interval | Input Frequency | `v_freq` AVG | `HI_FREQ` (PB0) |
| --- | --- | --- | --- |
| `4m..9.5m` | 1.0 kHz | **0.973 V** (ideal 1.00 V) | **0.00 V** |
| `14m..19.5m` | 2.5 kHz | **2.492 V** (ideal 2.50 V) | **5.00 V** |
