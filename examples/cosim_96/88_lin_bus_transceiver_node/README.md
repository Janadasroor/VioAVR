# 88: Automotive 12V Single-Wire LIN Bus Transceiver & Frame Tx/Rx Node

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **LIN Physical Layer**: `12 V` single-wire bus with `1 kΩ` master pull-up and `1 nF` bus capacitance (`τ = 1 µs` slew-rate limiting), open-drain TX switch (`PB0` / `do8`, active-high TXD pulling bus `< 1 V`), and `6.0 V` threshold RX comparator feeding `PD2` (`di26`).
- **Firmware (`firmware.c`)**: `19.2 kbps` Timer0 CTC frame transmitter sending a LIN 2.x header (**13-bit dominant Sync Break + delimiter + Sync `0x55` + Protected ID `0x3C`**), verifying its own bus echo on `PD2`, and asserting `FRAME_OK` on `PB1` (`do9`) when all echoed bits match.

## Build & Run
```bash
make all
make sim
```
