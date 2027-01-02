# 50: Bidirectional H-Bridge Peltier TEC Temperature Controller

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz regulating a Peltier thermoelectric cooler across cooling (`15 °C`) and heating (`35 °C`) setpoints.

## Overview
- **Power stage (`circuit.cir`)**: 12 V 4-switch H-bridge driven by `PB1` (`do9`, Leg A) and `PB2` (`do10`, Leg B) at 20 kHz, LC filter (`100 µH`, `47 µF`), and `R_tec=3 Ω`.
- **Thermal plant**: `1 V = 10 °C` (`2.5 V = 25 °C` ambient), `C_th=200 µF`, `R_th=10 Ω`, Seebeck (`+I` heats, `−I` cools) + Joule (`I²`) terms.
- **Control (`firmware.c`)**: Bipolar PI loop reading temp (`ADC0`, `channel=16`) and PWL setpoint (`ADC1`, `channel=17`: `1.5 V` → `3.5 V` at `8 ms`).

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
