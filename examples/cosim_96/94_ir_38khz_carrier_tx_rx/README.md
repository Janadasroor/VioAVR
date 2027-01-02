# 94: 38 kHz IR Carrier Modulator (NEC Burst) & Bandpass Receiver

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of a 38 kHz NEC-style infrared transmitter and analog TSOP-style bandpass receiver.

## Architecture
- **MCU (`firmware.c`)**: Hardware Timer1 38 kHz carrier (`ICR1 = 420`, `OCR1A = 140`, ~33% duty) on `PB1` (`do9`), gated in an NEC burst sequence (`1.5 ms` AGC → `0.8 ms` space → `0.56 ms` bit → `0.56 ms` space → `0.56 ms` bit). Continuously echoes active-low receiver output `PD2` (`di26`) to valid-pulse flag `PB0` (`do8`).
- **TX & RX (`circuit.cir`)**: `5 V` IR LED (`~100 mA` peak pulses) coupled into a `38 kHz` series-RLC bandpass filter (`L = 1 mH`, `C = 17.54 nF`, `R = 30 Ω`), Schottky envelope detector (`2 kΩ / 47 nF`), and active-low comparator.

## Build & Simulate
```sh
make
make sim
```
