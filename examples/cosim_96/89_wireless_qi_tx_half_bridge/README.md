# 89 — Qi Wireless Power Transfer (WPT) Resonant Half-Bridge TX

VioAVR + VioMATRIXC co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **TX Stage**: 12 V DC → complementary 125 kHz Timer1 half-bridge (`PB1` / `do9` HS, `PB2` / `do10` LS with dead-time) → series-resonant TX tank (`L_tx = 24 µH`, `C_tx = 68 nF`, `f_r ≈ 124.6 kHz`).
- **Wireless Coupling & RX**: Coupled (`K = 0.55`) to RX tank (`L_rx = 24 µH`, `C_rx = 68 nF`) → Schottky full-bridge rectifier → `47 µF` filter cap → `25 Ω` load.
- **Control**: TX coil current envelope feeds `ADC0` (`ch16`); firmware adjusts `ICR1` (resonant frequency control) to regulate delivered RX DC power. Heartbeat on `PB3`.

## Build & Run
```bash
make all
make sim
```
