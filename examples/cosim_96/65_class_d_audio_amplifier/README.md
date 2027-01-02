# 65 — Digital Class-D Full-Bridge Audio Amplifier

VioAVR + VioMATRIXC co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **Input**: 1 kHz sine wave (`2.5 V ± 1.5 V`) sampled via `avr_adc_bridge(channel=16 chip=0)` → `ADC0` (`PC0`).
- **PWM Output Stage**: 12 V full-bridge driven by complementary Timer1 62.5 kHz Fast PWM (`PB1` / `OC1A` non-inverting, `PB2` / `OC1B` inverting) with inverted B-source low-side gate drives.
- **Filter & Load**: Differential LC reconstruction filter (`L = 100 µH`, `C = 1 µF` per leg, `f_c ≈ 15.9 kHz`) driving an `8 Ω` speaker load. Heartbeat on `PB3`.

## Build & Run
```bash
make all
make sim
```
