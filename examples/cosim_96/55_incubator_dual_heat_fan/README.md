# 55: Precision Egg/Lab Incubator Dual-Actuator Controller

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of a 37.5°C incubator with PI heater and over-temperature cooling fan.

## Hardware Overview
- **Thermal Plant**: `0.1 V/°C` (`2.50 V = 25°C` ambient, `3.75 V = 37.5°C` setpoint, `tau = 1.0 ms`)
- **Heater**: Proportional `62.5 kHz` PWM (`PB1` / `OC1A` / `do9`), max `+25°C` rise
- **Cooling Fan**: Exhaust switch (`PB0` / `do8`) adding `600 Ω` thermal conductance to ambient
- **Heat Disturbance**: At `t = 8 ms`, external `1.6 mA` heat injection drives uncontrolled temp toward `~41°C`

## Firmware (`firmware.c`)
- Fixed-point PI heater loop regulating at `37.5°C` (`ADC 768`)
- Hysteretic cooling fan (`ON > 38.2°C`, `OFF < 37.8°C`); disables heater while fan runs

## Build & Run
```bash
make
make sim
```
