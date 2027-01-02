# 154: Medical Syringe Infusion Pump Controller (Constant Flow-Rate + Occlusion Shutoff)

VioAVR + VioMATRIXC co-simulation of an ATmega328P **syringe infusion pump controller** regulating motor flow rate via a PI loop with immediate latched occlusion pressure shutoff.

## System Architecture
- **Motor Plant**: `12 V` lead-screw DC motor (`R = 6 Ω`, `L = 500 µH`) with flyback diode and low-side switch driven by Timer1 `62.5 kHz` PWM on `PB1` (`do9` / `OC1A`).
- **Sensing**: Flow tachometer (`5 V/A` through `1 ms` filter -> `v_flow`) feeds `ADC0` (`channel=16`, target `2.50 V`). Occlusion pressure sensor (`v_occ`) feeds `ADC1` (`channel=17`), stepping from `1.0 V` (`0..10 ms`) to `4.2 V` (blocked IV line, `10..16 ms`).
- **Safety Logic**: Fixed-point Q8 PI loop regulates `v_flow` to `2.50 V` until `v_occ >= 3.50 V`, then immediately forces `OCR1A = 0` and latches `OCCLUSION_ALM` on `PB0` (`do8`).

## Build & Simulate
```bash
make all
make sim
```
