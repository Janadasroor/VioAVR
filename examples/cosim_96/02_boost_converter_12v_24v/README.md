# 02: 12V→24V Closed-Loop Boost Converter with Current Limiting

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz regulating a synchronous-free 50 kHz boost converter from 12 V DC to 24 V DC.

## Overview
- **Power stage (`circuit.cir`)**: 12 V input, 0.1 Ω current-sense shunt, 100 µH inductor, low-side `SW_MOS` switch, Schottky diode, 100 µF output cap (50 mΩ ESR), 48 Ω load (0.5 A @ 24 V) with a 1 ms 96 Ω load step at 5 ms.
- **Sensing**: 70 kΩ / 10 kΩ divider (`Vout/8`, 24 V → 3.0 V) on `ADC0`/`PC0` (`channel=16`); 10 V/V B-source current-sense amp (1 V/A) on `ADC1`/`PC1` (`channel=17`).
- **Firmware (`firmware.c`)**: Timer1 Fast PWM Mode 14 on `PB1` (`OC1A`) at 50 kHz (`ICR1=319`), soft-start ramp, Q8 fixed-point PI voltage loop, 75% max duty clamp (`OCR1A <= 240`), and software overcurrent foldback.

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
