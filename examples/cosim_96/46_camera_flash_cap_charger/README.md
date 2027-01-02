# Example 46: High-Voltage Photoflash Capacitor Flyback Charger (3.7V to 150V)

Closed-loop step-up flyback charger powered by a 3.7 V Li-ion cell, charging a 10 µF photoflash capacitor bank to 150 V with hysteretic PWM regulation and a `FLASH_READY` status flag.

## Architecture
- **Power stage**: 3.7 V battery -> 1:10 flyback transformer (`Lpri=20 µH`, `Lsec=2 mH`, `K=0.98`) with low-side MOSFET switch (`SW_MOS`) driven by Timer1 50 kHz Fast PWM (`PB1/OC1A`), RCD leakage clamp snubber, HV rectifier diode, `10 µF` flash capacitor, and `100 kΩ` bleed resistor.
- **Feedback**: 1/50 voltage divider (`490 kΩ / 10 kΩ`, `3.0 V` at `150 V`) into `ADC0` (`PC0`, `channel=16`).
- **Control**: ATmega328P firmware charges at 70% duty until `V_cap >= 150 V`, then disables PWM and asserts `FLASH_READY` (`PB0`) HIGH, re-enabling switching below `145 V` hysteresis.

## Build & Run
```bash
make all
make sim
```
