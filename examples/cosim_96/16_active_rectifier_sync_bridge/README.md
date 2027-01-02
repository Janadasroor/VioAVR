# 16: Active Synchronous Full-Bridge Rectifier with Zero-Cross Drive

Closed-loop VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of an active synchronous full-bridge rectifier powered from a 12 Vpk, 100 Hz AC source.

## Architecture
- **AC Source & Output**: `12 Vpk`, `100 Hz` sine (`vac_p`, `vac_n`) rectified into a `470 µF` (`20 mΩ` ESR) filter capacitor and `20 Ω` load.
- **Zero-Cross Polarity Comparators**: `V(vac_p, vac_n) > 0.3 V` → `PD2` (`di26`), `V(vac_n, vac_p) > 0.3 V` → `PD3` (`di27`) via `adc_bridge`.
- **Synchronous Bridge**: 4 low-`Ron` (`50 mΩ`) `SW_MOS` switches with anti-parallel body diodes driven as diagonal pairs (`PB1`/`do9` for positive half-cycle, `PB2`/`do10` for negative half-cycle).
- **Dead-Time Interlock (`firmware.c`)**: Both diagonal pairs are turned off for `20 µs` before reversing polarity, preventing shoot-through.
- **Note**: Because the polarity comparators check `|Vac| > 0.3 V` rather than `|Vac| > Vdc`, the bidirectional `SW_MOS` switches back-feed `C_out` into the falling AC source once `|Vac| < Vdc`, yielding full-wave rectified DC with deep ripple (`vdc_avg = 7.61 V`, `vdc_max = 11.93 V`, `vdc_min = 0.50 V`).

## Build & Run
```sh
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
