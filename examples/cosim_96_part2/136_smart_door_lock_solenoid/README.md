# Example 136: Smart Biometric Door Deadbolt Solenoid Driver (Jam-Current Protection + Auto-Relock)

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **Solenoid Power Stage**: `12 V` deadbolt actuator coil (`L_sol = 4 mH`, `R_sol = 6 ohm`) with freewheeling diode (`D_fw`), low-side MOSFET (`SW_MOS`, `PB1`/`OC1A`/`do9`, 5.0 kHz phase-correct PWM, prescaler 8), and `0.5 ohm` current sense shunt.
- **Current Sensing & Jam Protection**: `4x` sense amplifier (`2.0 V/A`) feeds `ADC0` (`channel=16`). Three consecutive readings at or above `2.15 A` (`ADC0 >= 880`) shut down the coil and clear `UNLOCKED`.
- **Sequencing (`di26` / `PD2` unlock trigger @ `t = 2.0 ms`)**:
  - `0–2 ms` (`IDLE`): Coil OFF (`0%`), `UNLOCKED` (`PB0`/`do8`) LOW.
  - `2–5 ms` (`PULL`): `100%` pull-in pulse (`15 × 200 us` Timer1 ticks).
  - `5–12 ms` (`HOLD`): `35%` hold PWM (`35 × 200 us` ticks), `UNLOCKED` asserted HIGH (`5.0 V`).
  - `>=12 ms` (`LOCKED`): Auto-relock, coil OFF (`0%`), `UNLOCKED` cleared LOW (`0.0 V`).

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 5u 16m 0 10u uic`)

| Window | Metric | Value |
| --- | --- | --- |
| Pull-In (`2.5–4.5 ms`) | `i_pull_avg` / `i_pull_max` | `1.55 A` / `1.79 A` |
| Hold (`6.0–11.0 ms`) | `i_hold_avg` | `0.63 A` |
| Hold (`6.0–11.0 ms`) | `UNLOCKED` (`PB0`) | `5.00 V` |
| Post-Relock (`13.0–16.0 ms`) | `i_relock_avg` | `1.67 mA` |
| Post-Relock (`13.0–16.0 ms`) | `UNLOCKED` (`PB0`) | `0.00 V` |
