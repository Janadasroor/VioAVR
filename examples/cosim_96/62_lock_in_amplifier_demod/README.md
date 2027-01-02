# 62: Synchronous Lock-In Amplifier Demodulator

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of a synchronous lock-in amplifier recovering a weak 1 kHz signal (`0.3 Vpp` → `0.9 Vpp` step at `t = 8 ms`) buried in a `1.5 Vpp` 3.7 kHz interferer and `2.5 V` DC bias.

## Architecture
- **MCU (`firmware.c`)**: Generates a 1 kHz square-wave reference on `PB0` (`do8`). Samples `ADC0` (`PC0`, `channel=16`) at 20 kHz (20 samples/cycle) via Timer0 CTC, multiplies `(ADC - 512)` by `±1` in phase with `PB0`, averages over a 3-cycle boxcar, and outputs the recovered amplitude via 10 kHz Timer1 Fast PWM DAC on `PB1` (`do9`).
- **Sensor & DAC (`circuit.cir`)**: Synthesizes `2.5 V + signal + 0.75·sin(2π·3700t)` into `ADC0` and filters `PB1` through a `1 kΩ / 470 nF` RC low-pass filter (`f_c ≈ 339 Hz`).

## Build & Simulate
```sh
make
make sim
```
