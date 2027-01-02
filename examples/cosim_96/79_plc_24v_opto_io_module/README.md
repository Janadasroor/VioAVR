# 79: 24V Industrial PLC Opto-Isolated Digital I/O Module

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of a 24 V PLC input module with optocoupler isolation, 1.5 ms software debounce, and 24 V relay output.

## Hardware Overview
- **Field Input**: `24 V` with a `50 µs` EMI glitch at `2.0 ms` and a bouncing press at `5.0..5.45 ms`
- **Opto-Isolator**: `2.2 kΩ` LED limit resistor + `1 kΩ / 10 nF` RC filter + behavioral phototransistor → `adc_bridge` → `PD2` (`di26`)
- **Relay Output**: `PB0` (`do8`) drives low-side switch → `24 V` relay coil (`240 Ω`, `5 mH`) + flyback diode → isolated `24 V` PLC load (`100 Ω`)

## Firmware (`firmware.c`)
- Polls `PD2` every `50 µs`; requires `30` consecutive matching samples (`1.50 ms`) before updating `PB0`

## Build & Run
```bash
make
make sim
```
