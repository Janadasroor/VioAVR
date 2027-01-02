# 146: SAE J1772 EVSE Control Pilot 1 kHz PWM & Vehicle State A/B/C Handshake

VioAVR + VioMATRIXC co-simulation of an ATmega328P **SAE J1772 EVSE controller** generating a `1 kHz` ±12 V Control Pilot signal and performing the State A → B → C handshake.

## System Architecture
- **Pilot Driver**: Timer1 Fast PWM Mode 14 (`ICR1 = 15999`, `1.000 kHz`) on `PB1` (`do9` / `OC1A`) -> ±12 V level shifter -> `1 kΩ` pilot resistor `R_cp`.
- **EV Load Network**: Diode + switched resistors modeling State A (open, `+12 V`, `0..4 ms`), State B (`2.74 kΩ`, `~+9 V`, `4..9 ms`), and State C (`2.74 kΩ || 1.3 kΩ = 882 Ω`, `~+6 V`, `9..16 ms`).
- **Peak Sensing & Relay**: Positive pilot scaled by `1/4` (`30k / 10k`) feeds `ADC0` (`channel=16`). Firmware peak-samples over `48` conversions (`~1.25 ms`), switches pilot duty to `50%` (`30 A`) in State B/C, and asserts `RELAY_ON` (`PB0` / `do8`) **only** in State C.

## Build & Simulate
```bash
make all
make sim
```
