# 72: 4-Segment Logarithmic Audio VU Meter with Peak-Hold LED Bar Graph

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **Audio Front-End**: 1 kHz sine stepping through quiet (`0.4 Vpk`, `0–4 ms`), nominal (`1.8 Vpk`, `4–8 ms`), and clip (`4.2 Vpk`, `8–12 ms`) into a precision full-wave rectifier and fast-attack / slow-decay envelope detector feeding `ADC0` (`channel=16`).
- **Firmware (`firmware.c`)**: Software peak-hold detector with timed decay driving 4 logarithmic-threshold bar-graph LEDs on `PB0..PB3` (`do8..do11`: `-18 dB`, `-9 dB`, `-3 dB`, `0 dB CLIP`).
- **Display**: Individual `330 Ω` current-limiting resistors and LED diodes on each segment (`led0_v..led3_v`).

## Build & Run
```bash
make all
make sim
```
