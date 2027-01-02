# 63: 3-Range Auto-Ranging Digital Ohmmeter

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of an auto-ranging ohmmeter with switched reference resistors.

## Hardware Overview
- **Reference Multiplexer (5 V excitation)**: `R_ref0 = 100 Ω` (`PB0` / `do8`), `R_ref1 = 1 kΩ` (`PB1` / `do9`), `R_ref2 = 10 kΩ` (`PB2` / `do10`)
- **Unknown DUT Sweep**: `150 Ω` (`0..4 ms`) → `2.2 kΩ` (`4..8 ms`) → `15 kΩ` (`8..12 ms`)
- **Sensing & Range Code**: `V_dut` → `ADC0` (`ch16`); 2-bit active range code on `PB3` / `PB4` (`do11` / `do12`)

## Firmware (`firmware.c`)
- Starts in Range 1 (`1 kΩ`), keeps `V_dut` within mid-scale `[1.0 V, 4.0 V]` (`ADC [205, 819]`)
- Automatically steps down (`R_ref0`) or up (`R_ref1`, `R_ref2`) with 60 µs settle delay per switch

## Build & Run
```bash
make
make sim
```
