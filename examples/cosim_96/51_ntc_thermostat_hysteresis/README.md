# 51: NTC Thermistor Bang-Bang Thermostat with Hysteresis

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC closed-loop co-simulation of an **NTC thermistor bang-bang thermostat with 10 °C hysteresis band (`55 °C–65 °C`) and thermal RC plant**.

## Architecture
- **NTC Divider**: 5 V supply with 10 kΩ pull-up and behavioral 10 kΩ NTC thermistor (`B = 3950 K`) feeding `ADC0` (`ch16`).
- **Thermal RC Plant**: Temperature node scaled `1 V = 20 °C`, `T_amb = 20 °C` (`1.0 V`), `C_th = 100 µF`, `R_th = 20 Ω` (`τ_cool = 2.0 ms`), heated by a relay-switched `5.0 V` (`10 Ω`) heater controlled by `PB0` (`do8`).
- **Firmware (`firmware.c`)**: Hysteresis controller turns heater ON below `55 °C` (`ADC ≥ 235`) and OFF above `65 °C` (`ADC ≤ 177`).

## Files
- `firmware.c` — AVR C hysteresis thermostat firmware
- `firmware.elf` / `firmware.hex` — Compiled ATmega328P binaries
- `circuit.cir` — SPICE netlist and steady-state cycling measurement script (`.tran 5u 20m 0 10u`)
- `.spiceinit` — Relative code-model loader
- `Makefile` — Build and simulation targets

## Build & Run
```bash
make all
make sim
```
