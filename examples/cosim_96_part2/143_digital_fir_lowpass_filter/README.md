# Example 143: Real-Time 8-Tap Digital FIR Low-Pass Noise Filter

Real-time DSP pipeline (`ADC0` → 8-tap symmetric integer FIR → `PWM DAC` → RC reconstruction) co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **Noisy Input**: `v_in(t) = 2.5 V + 1.0 V·sin(2π·100·t) + 0.8 V·sin(2π·2000·t)` (100 Hz signal + 2.0 kHz noise).
- **MCU (`atmega328p` @ 16 MHz)**:
  - **Timer2 CTC**: Exact `4.000 kHz` sampling ISR (`prescaler = 32`, `OCR2A = 124`).
  - **8-Tap Symmetric FIR**: `h = [1, 2, 4, 5, 5, 4, 2, 1] / 24` — unity DC gain, `0.978` at `100 Hz`, theoretical null at `2.0 kHz` (`fs / 2`).
  - **Timer1 PWM DAC**: Mode 14 Fast PWM (`ICR1 = 399`, `prescaler = 8` → `5.0 kHz` on `PB1 / OC1A / do9`), filtered by `R_filt = 1 kΩ`, `C_filt = 0.47 µF` (`fc = 338 Hz`). Note: `5.0 kHz` avoids aliasing against `.tran tmax = 10 µs`.

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics (`5m..25m`)

| Signal | Peak-to-Peak | Total RMS | AC RMS (`v - 2.5 V`) |
| --- | --- | --- | --- |
| `v_in` (100 Hz + 2 kHz noise) | 3.59 V | 2.659 V | 0.906 V |
| `v_out` (FIR-filtered 100 Hz) | **2.33 V** | **2.591 V** | **0.666 V** |
