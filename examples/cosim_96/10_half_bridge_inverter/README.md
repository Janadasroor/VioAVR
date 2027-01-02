# 10 — ±15V Split-Rail Half-Bridge Sinusoidal Inverter with Dead-Time

VioAVR + VioMATRIXC co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **Power Stage**: Split ±15 V DC rails, half-bridge `SW_MOS` + body diodes (`D_BODY`).
- **Filter & Load**: 2.2 mH inductor (`R_l1 = 0.1 Ω`), 10 µF capacitor (`R_esr = 0.05 Ω`, `f_c ≈ 1.07 kHz`) into a 20 Ω resistive load.
- **Firmware**:
  - Timer1 complementary phase-correct SPWM (Mode 10, `ICR1 = 320` → 25 kHz) on `PB1` (`OC1A`, high-side) and `PB2` (`OC1B`, low-side) with 625 ns dead-time (`DEADTIME = 10`).
  - 250-sample sine LUT in `PROGMEM` updated in the 25 kHz Timer1 overflow ISR to synthesize a 100.0 Hz sine wave.
  - Symmetric dead-time centering (`OCR1A` center = 155, `OCR1B = OCR1A + 10`) with modulation index `m_a ≈ 0.844`.

## Build & Run
```bash
make all
make sim
```
