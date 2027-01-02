# 95: Bell 202 AFSK / FSK Modem Transmitter with 6-Bit R-2R DAC

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of a continuous-phase Bell 202 FSK transmitter.

## Hardware Overview
- **DAC**: 6-bit R-2R resistor ladder (`10 kΩ / 20 kΩ`) on `PB0..PB5` (`do8..do13`)
- **Reconstruction Filter**: 2nd-order buffered `3.0 kHz` low-pass RC filter (`5.3 kΩ / 10 nF` × 2)
- **Line Interface**: `10 µF` AC coupling capacitor into `600 Ω` load
- **Data Input**: `PD2` (`di26`), stepping `1` (Mark, `1200 Hz`, `0..5 ms`) → `0` (Space, `2200 Hz`, `5..10 ms`)

## Firmware (`firmware.c`)
- Continuous-phase DDS (16-bit phase accumulator, 64-entry 6-bit sine LUT) clocked at exact `25.0 kHz` via Timer1 CTC (`OCR1A = 639`)

## Build & Run
```bash
make
make sim
```
