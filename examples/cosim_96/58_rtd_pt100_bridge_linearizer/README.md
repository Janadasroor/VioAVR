# 58: PT100 RTD Bridge with Callendar-Van Dusen Linearization

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz reading a behavioral PT100 RTD, computing linearized temperature via inverse Callendar-Van Dusen, and outputting `20 mV/°C` via an RC-filtered PWM DAC.

## Overview
- **Analog front-end (`circuit.cir`)**: 1 mA excitation across PT100 (`R(T) = 100·(1 + 3.9083e-3·T − 5.775e-7·T²)`) stepping `0 °C → 100 °C → 200 °C`, differential amp (`G = 25`, subtracting `100 mV` offset) into `ADC0` (`channel=16`).
- **Linearizer & DAC (`firmware.c`)**: Self-contained quadratic Callendar-Van Dusen solver (no `libm` dependency) driving Timer1 62.5 kHz 8-bit PWM on `PB1` (`do9`) through a `2 kΩ / 100 nF` RC filter (`0.0 V @ 0 °C`, `2.0 V @ 100 °C`, `4.0 V @ 200 °C`).

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
