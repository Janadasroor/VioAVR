# 29: 4-Cell Li-Ion BMS Passive Bleed Cell Balancer & OVP/UVP

VioAVR + VioMATRIXC co-simulation example monitoring and balancing 4 series Li-Ion cells (`C1..C4 = 1 mF`, initial voltages `4.18 V`, `3.95 V`, `4.12 V`, `3.90 V`) with an ATmega328P (@ 16 MHz).

## Architecture
- **MCU (`firmware.c`)**:
  - Reads differential cell voltages on **ADC0–ADC3 (`PC0–PC3`, channels `16–19`)**
  - Enables passive bleed MOSFETs (**PB0–PB3 / `do8–do11`**) for any cell `> ~30 mV` above `V_min`
  - Asserts **PB4 (`do12`)** on OVP (`> 4.20 V`) or UVP (`< 3.00 V`)
- **Analog Stage (`circuit.cir`)**:
  - 4 series scaled cells (`1 mF`, initial spread `280 mV`)
  - Differential B-source sense amplifiers and `10 Ω` passive bleed resistors

## Build & Run
```bash
make all
make sim
```
