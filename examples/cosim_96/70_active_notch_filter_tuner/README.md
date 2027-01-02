# 70: Digitally Switched 500 Hz Notch Filter Hum Suppressor

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of a digitally switched series-LC shunt notch filter that suppresses a `500 Hz` hum interferer (`1.0 Vpk`) while passing a `2 kHz` audio tone (`1.0 Vpk`).

## Architecture
- **Audio & Notch (`circuit.cir`)**: `1.0 Vpk` 2 kHz + `1.0 Vpk` 500 Hz driven through `R_in = 1 kΩ`. Shunt notch branch (`L = 100 mH`, `C = 1.013 µF`, `R_ser = 2 Ω`, `f_0 ≈ 500.05 Hz`) switched in by `SW_NOTCH` (`Ron = 0.5 Ω`).
- **MCU (`firmware.c`)**: Monitors digital enable command on `PD2` (`di26`, asserted at `t = 6 ms`), engages the notch switch on `PB0` (`do8`), and illuminates `NOTCH_ACTIVE` on `PB1` (`do9`).

## Build & Simulate
```sh
make
make sim
```
