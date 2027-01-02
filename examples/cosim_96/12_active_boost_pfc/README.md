# 12: AC-DC Active Boost Power Factor Correction (PFC) Pre-Regulator

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz implementing dual-loop boost PFC from a 12 Vrms / 100 Hz AC input to a regulated 28 V DC bus.

## Overview
- **Power stage (`circuit.cir`)**: 12 Vrms / 100 Hz AC source, full-bridge diode rectifier, 200 µH inductor, 0.1 Ω shunt, low-side `SW_MOS` switch driven by `PB1` (`do9`) at 40 kHz, boost diode, 220 µF bus cap (`IC=24`), 100 Ω load.
- **Sensing**: `Vrect/6` on `ADC0` (`channel=16`), `I_L` (1 V/A) on `ADC1` (`channel=17`), `Vbus/10` on `ADC2` (`channel=18`).
- **Firmware (`firmware.c`)**: Dual-loop outer `Vbus` PI + inner current shaping (`I_ref ∝ Vrect`) with duty feedforward and overcurrent limit.

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
