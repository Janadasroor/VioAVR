# 31: 5V Supercapacitor Backup UPS with Automatic Switchover & Boost

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of an automatic backup UPS powered by a supercapacitor boost converter.

## Hardware Overview
- **Main Rail**: 5.0 V PWL dropping to 0 V at `t = 3 ms`, isolated via `SW_MAIN` (`PB0` / `do8`)
- **Supercapacitor**: `C_sc = 20 mF` (`IC = 2.7 V`, `ESR = 50 mΩ`)
- **Boost Stage**: `47 uH` inductor, low-side `SW_BOOST` (`PB1` / `OC1A` / `do9` at 40 kHz), Schottky rectifier
- **Protected Load**: `C_out = 100 uF` (`IC = 5.0 V`, `ESR = 50 mΩ`), `R_load = 25 Ω` (`0.2 A` @ `5.0 V`)
- **Sensing**: `V_main/2` → `ADC0` (`ch16`), `V_load/2` → `ADC1` (`ch17`)

## Firmware (`firmware.c`)
- Monitors `V_main`; when `< 4.5 V`, opens `PB0` immediately to prevent back-feeding
- Engages 40 kHz boost PI loop (seeded at ~49% feedforward duty) to regulate `V_load` at 5.0 V during outage

## Build & Run
```bash
make
make sim
```
