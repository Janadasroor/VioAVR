# 38: DC Bus Pre-Charge Resistor & Bypass Relay Soft-Start Controller

Closed-loop VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of a 48 V DC bus pre-charge and bypass relay soft-start controller.

## Architecture
- **Power Stage**: `48 V` DC bus charges a `470 µF` (`20 mΩ` ESR) bulk capacitor bank through a `10 Ω` pre-charge resistor (limits inrush to `4.8 A` peak).
- **Bypass Relay & Load**: `SW_RELAY` (`Ron = 50 mΩ`, driven by `PB0`/`do8`) bypasses the pre-charge resistor and enables the `48 Ω` downstream load (`1 A @ 48 V`) once pre-charge reaches 90% (`43.2 V`).
- **Control (`firmware.c`)**: `ADC0` (`ch 16`) monitors `V_cap / 12` (`110 kΩ / 10 kΩ`). At `≥ 737` counts (`43.2 V`), firmware latches `PB0` (relay closed) and `PB1` (`READY` indicator).

## Build & Run
```sh
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
