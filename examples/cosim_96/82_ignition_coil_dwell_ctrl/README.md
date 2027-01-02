# 82: Automotive Inductive Ignition Coil Dwell Controller

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz computing battery-voltage-compensated dwell and firing a coupled inductive ignition coil on crank triggers.

## Overview
- **Power stage (`circuit.cir`)**: 14 V battery, coupled coil (`L_p=5 mH, R_p=0.8 Ω`, `L_s=500 mH`, `K=0.98`), IGBT switch on `PB0` (`do8`), `300 V` collector clamp, `0.1 Ω` shunt, `500 kΩ` scaled spark-gap load.
- **Control (`firmware.c`)**: Detects crank trigger rising edges on `PD2` (`di26`, at `1 ms` and `7 ms`), reads `V_bat/4` on `ADC0` (`channel=16`), computes compensated dwell (`~3.1 ms @ 14 V` for `~6.5 A`), and opens `PB0` to fire the spark.

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
