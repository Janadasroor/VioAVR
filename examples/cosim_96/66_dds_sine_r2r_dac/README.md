# 66: DDS Sine Function Generator with 6-Bit R-2R Ladder DAC & Filter

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz running a 16-bit phase-accumulator DDS engine driving a 6-bit R-2R ladder DAC and 2nd-order 4 kHz RC reconstruction filter.

## Overview
- **Analog stage (`circuit.cir`)**: 6-bit R-2R ladder (`R=10 kΩ`, `2R=20 kΩ`) on `PB0..PB5` (`do8..do13`, LSB=PB0, MSB=PB5), 2nd-order passive RC low-pass filter (`f_c ≈ 4 kHz`).
- **DDS firmware (`firmware.c`)**: 64-entry sine LUT updated by Timer0 CTC ISR at `~32.26 kHz`; steps `500 Hz → 1000 Hz` at `4 ms` based on `ADC0` (`channel=16`) frequency knob.

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
