# 34: Dual-Rail 12V Active Ideal-Diode OR-ing Redundant Power Switch

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz managing seamless failover between two redundant 12 V rails.

## Overview
- **Power stage (`circuit.cir`)**: Rail A (`12.2 V` → `0 V` fault at `5 ms`) and Rail B (`12.0 V` constant) feeding a shared `220 µF` / `10 Ω` bus through low-`Ron` `SW_MOS` switches + body diodes driven by `PB1` (`do9`) and `PB2` (`do10`).
- **Sensing**: `V_a/4` on `ADC0` (`channel=16`), `V_b/4` on `ADC1` (`channel=17`), `V_bus/4` on `ADC2` (`channel=18`).
- **Control (`firmware.c`)**: Enables rails with `V_rail >= V_bus - 0.15 V` (with hysteresis) and disconnects Rail A on fault to block reverse current.

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
