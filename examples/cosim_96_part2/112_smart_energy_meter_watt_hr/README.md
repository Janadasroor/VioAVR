# Example 112: Smart Digital Energy Meter (Real-Time Instantaneous Power & Wh Pulse Integrator)

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **AC Mains & Stepped Load**: 50 Hz sine source (`12 Vpk` = `8.485 Vrms`) driving a resistive load with a `0.2 ohm` low-side current shunt. The load steps at `t = 30 ms` from `12 ohm` (~6 W) to `4 ohm` (`12 || 6 ohm`, ~18 W).
- **Analog Front-End**:
  - `V_sense = 2.5 + 0.15 * V_ac` (`±12 Vpk -> 0.70..4.30 V`) -> `ADC0` (`channel=16`).
  - `I_sense = 2.5 + 3.00 * V_shunt` (`0.6 V/A`) -> `ADC1` (`channel=17`).
- **Firmware Processing**:
  - Samples `(v, i)` pairs and computes instantaneous power `p(t) = (v - 512) * (i - 512)`.
  - Averages `p(t)` with a two-bin sliding 10 ms boxcar filter (`BIN_SAMPLES = 96` pairs per 5 ms bin) to cancel the 100 Hz power ripple and outputs `P_DAC` on `PB1` (`OC1A`/`do9`, 3.92 kHz phase-correct PWM, prescaler 8, RC filtered with `4.7k / 1uF`).
  - Integrates `energy_acc += p(t)` and emits calibrated energy pulses on `PB0` (`do8`, `PULSE_OUT`) every `2,500,000` counts²·samples.

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 20u 60m 0 40u uic`)

| Window | Metric | Value |
| --- | --- | --- |
| Low Load (`10–28 ms`, `12 ohm`) | `pdac_low_avg` | `1.17 V` |
| High Load (`40–58 ms`, `4 ohm`) | `pdac_high_avg` | `3.34 V` (`2.86×` low load) |
| Low Load (`0–30 ms`) | `pulses_low` | `4` rising edges |
| High Load (`30–60 ms`) | `pulses_high` | `12` rising edges (`3.00×` low load) |
