# 33 — 12V Smart eFuse / Hot-Swap Controller

VioAVR + VioMATRIXC closed-loop co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **Power Path**: 12 V bus → high-side `VDMOS` pass switch → `0.1 Ω` shunt → `100 µF` bulk cap + `12 Ω` nominal load (`~1.0 A`).
- **Gate Drive**: `PB1` (`OC1A`, `do9`) Timer1 40 kHz PWM soft-start ramp (`0 → 100%`) into an RC slew network (`1 kΩ / 100 nF`) with fast turn-off diode and floating charge-pump drive (`V_gs = 0..6 V`).
- **Current Sense & Fault**: 10× shunt amp (`1.0 V/A`) into `avr_adc_bridge(channel=16 chip=0)` → ADC0 (`PC0`). A `1.5 Ω` short-circuit fault switches in at `t = 6.0 ms` (`> 6 A` spike). Firmware trips the eFuse OFF within `< 200 µs` when `I > 3.0 A` and latches `FAULT` HIGH on `PB0` (`do8`).

## Build & Run
```bash
make all
make sim
```
