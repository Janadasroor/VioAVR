# Example 151: ISO 7637-2 Automotive Load-Dump Surge Protector

Active series pass-FET load-dump clamp protecting a `24 Ω` ECU rail against a `60 V` ISO 7637-2 transient surge, co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **Automotive Rail**: `13.5 V` nominal (`Rs = 2 Ω`) with a `60 V` load-dump transient spike (`t = 4..12 ms`).
- **Protection Stage**: Series pass MOSFET `SW_PASS` (`PB1 / do9`, `Ron = 0.05 Ω`) feeding `C_ecu = 100 µF` and `R_ecu = 24 Ω` (`12.44 V` nominal under load).
- **Sensing & Firmware (`atmega328p` @ 16 MHz)**:
  - `ADC0` (`PC0`, `channel=16`): `V_in / 16` divider (`150k / 10k`, trip `> ~17.2 V`, recover `< ~15.6 V`).
  - `ADC1` (`PC1`, `channel=17`): `V_ecu / 8` divider (`70k / 10k`, trip `> ~16.0 V`, recover `< ~14.1 V`).
  - Immediately disconnects `SW_PASS` and asserts `SURGE_FAULT` (`PB0 / do8`) during the surge; cleanly reconnects after `10` consecutive stable loops (~0.5 ms debounce).

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics

| Metric | Value | Notes |
| --- | --- | --- |
| `vin_pk` | **60.00 V** | Peak ISO 7637-2 surge input |
| `vecu_pk` | **16.71 V** | Safely clamped `< 24 V` (**43.3 V** blocked) |
| `vecu_pre_avg` (`1m..3.8m`) | **12.44 V** | `SURGE_FAULT = 0.00 V` |
| `flt_surge` (`4m..12m`) | **5.00 V** | `SURGE_FAULT` asserted |
| `vecu_rec_avg` (`14m..17.8m`) | **12.44 V** | Clean reconnect, `SURGE_FAULT = 0.00 V` |
