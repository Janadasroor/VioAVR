# 140: OOK / ASK RF Carrier Transmitter & Diode Envelope Receiver

VioAVR + VioMATRIXC co-simulation of a 100 kHz OOK/ASK RF link with a resonant LC tank bandpass filter, Schottky diode envelope detector, and adaptive threshold baseband slicer.

## Architecture
- **MCU**: ATmega328P @ 16 MHz (`firmware.c` -> `firmware.hex`)
- **TX Carrier**: Timer1 Fast PWM (`100 kHz`, mode 14, `ICR1 = 159`) on `PB1` (`OC1A` / `do9`) gated with `10110010` at `1 ms/bit`.
- **RF Front-End**: Parallel resonant LC tank (`L = 253.3 uH`, `C = 10 nF`, `f0 = 100 kHz`) feeding a Schottky diode envelope detector (`C_env = 22 nF`, `R_env = 4.7 k`).
- **RX Slicer**: `ADC0` (`channel=16` via `avr_adc_bridge`) sampled with adaptive peak/trough threshold tracking and hysteresis, driving `RX_DATA` on `PB0` (`do8`).

## Build & Run
```bash
make        # compiles firmware.elf and firmware.hex
make sim    # runs ngspice batch co-simulation (circuit.cir)
```
