# 11 — 24V DC Three-Phase 6-Switch SVPWM Inverter

VioAVR + VioMATRIXC co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **DC Bus**: 24 V DC feeding 3 complementary half-bridge legs (`SW_MOS` + `D_BODY`, low-side driven via inverted B-sources).
- **PWM Outputs**: Synchronized 8-bit phase-correct PWM (~31.37 kHz, `GTCCR` prescaler sync) on:
  - `PD6` (`OC0A`, `do30`) — Phase U
  - `PB1` (`OC1A`, `do9`) — Phase V
  - `PB3` (`OC2A`, `do11`) — Phase W
- **Modulation**: 96-entry SVPWM (`sin(θ) + (1/6)sin(3θ)` normalized by `2/√3`, `m = 0.90`) lookup table updated in `TIMER0_OVF_vect` at ~100 Hz fundamental (`99.57 Hz`).
- **Filter & Load**: 3-phase LC filter (`2.2 mH`, `10 µF`) driving a balanced Y-connected `20 Ω` load.

## Build & Run
```bash
make all
make sim
```
