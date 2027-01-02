# 170: Digitally Controlled Guitar Overdrive Pedal (Diode Soft Clipper)

VioAVR + VioMATRIXC co-simulation of an ATmega328P-switched **guitar overdrive pedal** with anti-parallel silicon diode soft clipping in an op-amp feedback loop.

## Circuit & Architecture
- **Input Signal**: `440 Hz`, `0.2 Vpk` guitar pickup sine wave.
- **Overdrive Stage**: Inverting op-amp (`R_in = 10 kΩ`, `R_f = 100 kΩ`) with anti-parallel silicon clipping diodes (`D1`, `D2`, `Is = 1e-14`) producing warm symmetrical soft clipping.
- **Digital Switching & Monitor**: Footswitch on `PD2` (`di26`) switches Clean (`0..8 ms`) → Overdrive (`8..16 ms`); MCU toggles analog bypass/drive switches (`SW_OD` on `PB0`/`do8`), `LED_OD` (`PB1`/`do9`), and monitors level on `ADC0` (`channel=16`).

## Build & Simulate
```bash
make all
make sim
```
