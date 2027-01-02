# Example 168: Electro-Pneumatic Proportional Pressure Regulator (Fill/Exhaust Dual Solenoid Valves)

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **Pneumatic Chamber RC Model**: `5.0 V` (`100 PSI`, `50 mV/PSI`) supply pressurizes `C_tank = 2.2 uF` (`ic = 0.5 V`, `R_leak = 100k`) through `SW_FILL` (`PB0`/`do8`) and `R_fill = 500 ohm`, and bleeds to `0 V` through `SW_EXH` (`PB1`/`do9`) and `R_exh = 500 ohm`.
- **Feedback & Setpoint**:
  - Chamber pressure `v_press` feeds `ADC0` (`channel=16`).
  - Target pressure command `v_set` feeds `ADC1` (`channel=17`): `3.50 V` (`70 PSI`, `0–10 ms`) stepping down to `1.50 V` (`30 PSI`, `10–22 ms`).
- **3-State Hysteresis Controller**: Mutually exclusive valve drive with deadband (`DEAD_EXIT = ±10` counts, `DEAD_ENTER = ±4` counts) and 1-in-3 fine-pulsing inside `±36` counts for fast response without overshoot or valve chatter.

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 5u 22m 0 10u uic`)

| Window | Metric | Value |
| --- | --- | --- |
| High Target (`6.0–9.5 ms`, `3.50 V`) | `p_hi_avg` (`min–max`) | `3.48 V` (`3.45–3.52 V`) |
| Pressurize (`0–5 ms`) / Hold (`6–9.5 ms`) | `SW_FILL` avg | `1.29 V` (`25.8%`) / `0.08 V` (`1.5%`) |
| Low Target (`17.0–21.5 ms`, `1.50 V`) | `p_lo_avg` (`min–max`) | `1.47 V` (`1.45–1.62 V`) |
| Bleed (`10–15 ms`) / Hold (`17–21.5 ms`) | `SW_EXH` avg | `0.94 V` (`18.8%`) / `0.12 V` (`2.4%`) |
