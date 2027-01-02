# 64: True-RMS AC Voltmeter with Mid-Rail Biasing & Digital Square-Mean-Root

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **AC Input**: 500 Hz waveform with 25% 3rd-harmonic distortion (`1500 Hz`) stepping from `1.00 Vrms` (`0–8 ms`) to `2.00 Vrms` (`8–16 ms`), attenuated `1:2` and centered on a `2.5 V` mid-rail bias feeding `ADC0` (`channel=16`).
- **Firmware (`firmware.c`)**: Exact `10 kHz` Timer0 CTC sampling (`20` samples per `2 ms` cycle), mid-rail DC offset removal (`adc - 512`), sum-of-squares accumulation, integer `isqrt32(sum_sq / 20)`, and `5 kHz` Timer1 PWM DAC output on `PB1` (`do9`) scaled to `1.0 V` per `1.0 Vrms`.
- **Analog Output**: RC low-pass filter (`2 kΩ`, `0.25 µF`) producing the smoothed True-RMS DC output `v_rms_out`.

## Build & Run
```bash
make all
make sim
```
