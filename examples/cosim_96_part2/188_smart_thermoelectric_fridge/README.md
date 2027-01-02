# Example 188: Smart Thermoelectric (Peltier) Mini-Fridge Controller

Closed-loop ATmega328P + VioMATRIXC electro-thermal co-simulation of a 12 V LC-filtered Peltier thermoelectric refrigerator controller.

## Architecture
- **Power Stage**: 12 V buck-style low-ripple PWM driver (`S_buck`, `D_fw`, 470 µH inductor, 47 µF capacitor) feeding a 3.6 Ω Peltier TEC element and 0.1 Ω current-sense shunt.
- **Thermal Plant**: Scaled RC cabinet thermal model (`vtemp` at 100 mV/°C; ambient 25 °C, initial 20 °C, target setpoint 5 °C / 0.50 V) with a warm door-open heat-load disturbance at 4.0–5.5 ms.
- **ATmega328P Firmware (`firmware.c`)**:
  - `ADC0` (PC0): Cabinet temperature feedback.
  - `ADC1` (PC1): TEC current-sense feedback (1.0 V/A, 3.5 A foldback limit).
  - `PB1` (`OC1A`): 62.5 kHz Fast PWM PI controller regulating cabinet temperature to 5 °C.
  - `PB0`: Heat-sink fan enable; `PB2`: `COLD_OK` status (≤ 7.5 °C); `PB3`: over-current foldback flag.

## Build & Run
```bash
make
make sim
```
