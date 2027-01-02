# Example 111: Dynamic Voltage Restorer (DVR) Series AC Sag Compensator

Series-injected Dynamic Voltage Restorer (DVR) co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **AC Grid**: 50 Hz, 12.0 Vpk nominal (8.49 Vrms) with a **35% voltage sag** (7.8 Vpk) during `t = 20 ms .. 50 ms`, feeding a sensitive `20 Ω` load.
- **MCU**: ATmega328P @ 16 MHz (`step=1e-6` in `d_cosim`).
  - `ADC0` (`PC0`, `channel=16`): senses full-wave rectified grid voltage (`|Vgrid| / 4.0`, 12.0 Vpk → 3.00 V / 614 counts, 7.8 Vpk → 1.95 V / 399 counts).
  - Software half-cycle peak detector (`380` samples ≈ 10 ms) with fast recovery attack and hysteretic sag threshold (`540` / `470` counts).
  - `PB1` (`OC1A` / `do9`): 2 kHz Fast PWM (`ICR1 = 999`, prescaler = 8) drives `SW_DVR` proportionally to sag depth (`duty = err * 333 / 102`).
  - `PB0` (`do8`): asserts `SAG_COMP` high (`5 V`) while sag compensation is active.
- **Power Stage**: `SW_DVR` + fast RC averaging filter (`R_filt = 500 Ω`, `R_dvr_pd = 500 Ω`, `C_filt = 0.47 µF`) commands an in-phase series injection source (`6.0 Vpk` full-scale @ 5 V cmd) summed in series between `grid` and `load`.

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics

| Interval | `Vgrid` RMS | `Vload` RMS | Notes |
| --- | --- | --- | --- |
| Pre-sag (`0..20m`) | 8.49 V | **8.49 V** | Bypass (zero injection) |
| During 35% sag (`25m..48m`) | 5.69 V | **8.44 V** | Restored to 99.4% of nominal; `SAG_COMP = 5.00 V` |
| Post-sag recovery (`52m..70m`) | 8.83 V | **9.27 V** | `SAG_COMP = 0.00 V` (`58m..70m`) |
