# Example 152: EV HV Battery Insulation Monitoring Device (IMD) Chassis-Leakage Detector

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **Floating 400 V HV Battery**: Balanced `+200 V` / `-200 V` stack around chassis ground (`0`), with symmetric `1 MΩ` baseline leakage (`R_par_p`, `R_par_n`).
- **Insulation Fault Injection (`R_iso`, `HV+` to chassis)**: Healthy `2 MΩ` during `0–8 ms`; drops to hazardous `50 kΩ` (`2 MΩ || 51.3 kΩ`) at `t = 8.0 ms`.
- **Active Bridge Measurement (`SW_POS` `PB0`/`do8`, `SW_NEG` `PB1`/`do9`)**: Timer1 CTC Mode 4 (`1.0 kHz`, `1.0 ms` per phase) alternates `200 kΩ` injection branches to chassis while `ADC0` (`channel=16`) samples `v_imd = |V(HV-)| / 100`.
- **Fault Latching**: Two consecutive `SW_NEG`-phase readings `>= 410` counts (`2.00 V`, corresponding to `R_iso < ~120 kΩ`) latch `ISO_FAULT` (`PB2`/`do10`) HIGH and open `HV_OK` (`PB3`/`do11`) LOW.

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 5u 16m 0 10u uic`)

| Window | `v_imd` Avg / Min (`SW_NEG`) | `ISO_FAULT` (`PB2`) | `HV_OK` (`PB3`) |
| --- | --- | --- | --- |
| Healthy (`2.0–7.5 ms`, `2 MΩ`) | `2.01 V` / `0.80 V` | `0.00 V` | `5.00 V` |
| Fault (`10.0–15.5 ms`, `50 kΩ`) | `3.44 V` / `3.11 V` | `4.06 V` (latches `0 -> 5 V` @ `~11 ms`) | `0.94 V` (opens `5 -> 0 V` @ `~11 ms`) |
