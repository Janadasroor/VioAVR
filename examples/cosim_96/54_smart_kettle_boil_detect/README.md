# 54: Smart Electric Kettle with Boil Plateau Detection

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of a smart electric kettle that detects the boiling plateau (`T ≥ 97 °C` and `dT/dt ≈ 0` sustained for `1.5 ms`), shuts off the heater relay, and asserts `BOIL_DONE`.

## Architecture
- **Thermal Plant (`circuit.cir`)**: `1 V = 25 °C` (`C_th = 100 µF`, `IC = 0.8 V = 20 °C`). Heated by a relay-controlled `12 Ω` element on `PB0` (`do8`). Smooth diode clamp at `~4.0 V` (`100 °C`) models latent heat of vaporization.
- **MCU (`firmware.c`)**: Samples temperature via `ADC0` (`PC0`, `channel=16`) every `100 µs` using Timer0 CTC. After 15 consecutive samples (`1.5 ms`) with `ADC ≥ 795` (`~97 °C`) and `|ΔADC| ≤ 4`, clears `PB0` (`do8 = 0`, relay OFF) and sets `PB1` (`do9 = 1`, `BOIL_DONE` LED ON).

## Build & Simulate
```sh
make
make sim
```
