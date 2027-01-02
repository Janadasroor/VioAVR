# 48: Photodiode Ambient-Light Sensor (ALS) Automatic Display Backlight Controller

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **ALS Front-End**: Behavioral photodiode current source (`I_lux`: `10 µA` dark → `100 µA` indoor at `4 ms` → `400 µA` sunlight at `8 ms`) into a transimpedance amplifier (`R_f = 10 kΩ`, `C_f = 10 nF` → `0.1 V`, `1.0 V`, `4.0 V`) feeding `ADC0` (`channel=16`).
- **Firmware (`firmware.c`)**: EMA smoothing (`α = 0.25`) + hysteresis zone selection driving Timer1 5 kHz Fast PWM on `PB1` (`OC1A` / `do9`): **15%** (dark), **50%** (indoor), and **95%** (sunlight).
- **LED Backlight Strip**: 12 V 3-LED strip with series current limiting (`~100 mA` peak), RC-averaged brightness sense node (`led_dim`), and zero-volt current sense (`V_isense`).

## Build & Run
```bash
make all
make sim
```
