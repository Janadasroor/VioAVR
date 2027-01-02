# 06: 12V → 3.3V Two-Phase 180° Interleaved Buck Converter

Closed-loop VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of a 12V→3.3V, 1A two-phase 180° interleaved buck converter.

## Architecture
- **PWM (40 kHz, Timer1 Mode 10 Phase-Correct, `ICR1 = 200`)**
  - Phase A (`OC1A` / `PB1` / `do9`): Non-inverting, pulse centered at `BOTTOM` (0°).
  - Phase B (`OC1B` / `PB2` / `do10`): Inverting with `OCR1B = ICR1 - duty`, pulse centered at `TOP` (180°).
- **Power Stage**
  - Two parallel synchronous-free Schottky buck stages (`SW_MOS`, `D_SCHOTTKY`, `68 µH`, `50 mΩ` DCR each) summing into a shared `100 µF` (`30 mΩ` ESR) output capacitor and `3.3 Ω` load (1.0 A @ 3.3 V).
- **Closed-Loop Control (`firmware.c`)**
  - `ADC0` (`PC0`, `channel=16 chip=0`) samples `Vout` directly (AVCC = 5 V reference → 3.3 V = 676 counts).
  - Fixed-point PI regulator with linear soft-start ramp and anti-windup clamping runs in `ISR(ADC_vect)`.

## Build & Run
```sh
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
