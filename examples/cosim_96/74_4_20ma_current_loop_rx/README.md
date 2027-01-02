# 74: Industrial 4–20 mA Current-Loop Receiver (NAMUR NE43)

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz classifying a 4–20 mA loop across wire-break, healthy, and overrange conditions per NAMUR NE43.

## Overview
- **Analog front-end (`circuit.cir`)**: PWL current transmitter (`2.0 mA → 12.0 mA → 18.0 mA → 22.5 mA`) into a precision `200 Ω` burden resistor (`0.4 V`, `2.4 V`, `3.6 V`, `4.5 V`) and `1 kΩ / 100 nF` RC filter into `ADC0` (`channel=16`).
- **Firmware (`firmware.c`)**: Classifies `PB0` (`do8` = `LOOP_OK`), `PB1` (`do9` = `WIRE_BREAK` < 3.6 mA), `PB2` (`do10` = `OVERRANGE` > 21 mA).

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
