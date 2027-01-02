# Example 128: High-Voltage Piezo Nanopositioner Stage (0–60V Boost Driver + Strain-Gauge Feedback)

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **High-Voltage Boost Stage**: `12 V` supply -> `L = 220 uH` (`R_l1 = 0.1 ohm`) -> low-side boost MOSFET (`SW_CHG`, `PB1`/`OC1A`/`do9`, 40 kHz phase-correct PWM) -> Schottky diode (`D_bst`) -> capacitive piezo stack (`C_piezo = 2.2 uF`, `R_leak = 10k`).
- **Controlled Bleed Path**: `SW_DIS` (`PB2`/`do10`) drives a bleed MOSFET in series with `R_dis = 4.7k` to discharge excess voltage when `V_piezo` overshoots the target by more than `~1.5 V` (`err < -20` counts).
- **Feedback & Target Scaling**:
  - Strain-gauge divider (`140k / 10k`, `V_piezo / 15`) feeds `ADC0` (`channel=16`): `30 V -> 2.00 V`, `50 V -> 3.33 V`.
  - Displacement command feeds `ADC1` (`channel=17`): `2.00 V` (`0–8 ms`, `30 V` target) stepping to `3.33 V` (`8–16 ms`, `50 V` target).
- **Controller**: Q10 fixed-point PI loop (`KP = 768`, `KI = 18`, `MAX_DUTY = 140/200 = 70%`) with conditional-integration anti-windup and active overshoot bleed.

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 2u 16m 0 4u uic`)

| Window | Target | `vp_avg` | `vp_min–vp_max` |
| --- | --- | --- | --- |
| `5.0–7.8 ms` | `30.0 V` (`2.00 V` cmd) | `28.83 V` | `27.05–30.80 V` |
| `13.0–15.8 ms` | `50.0 V` (`3.33 V` cmd) | `48.03 V` | `43.96–53.28 V` |
