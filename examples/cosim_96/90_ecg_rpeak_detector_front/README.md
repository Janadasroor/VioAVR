# 90: Biomedical ECG AFE & Real-Time Pan-Tompkins R-Peak Detector

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz detecting sharp QRS R-peaks through an instrumentation amplifier and RC bandpass filter while rejecting T-waves and common-mode baseline wander.

## Overview
- **AFE (`circuit.cir`)**: Synthetic differential ECG (`1.5 mV` R-peaks at `2 ms`, `6 ms`, `10 ms` + `0.5 mV` T-waves + `60 mV` common-mode wander), `G=1000` INA (80 dB CMRR, `1.5 V` ref), RC bandpass (`f_hp≈100 Hz`, `f_lp≈1.59 kHz`) → `ADC0` (`channel=16`).
- **Detector (`firmware.c`)**: Amplitude + slope threshold with `2.0 ms` refractory blanking; outputs `0.5 ms` pulse on `PB0` (`do8`) and toggles heart-rate indicator on `PB1` (`do9`).

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
