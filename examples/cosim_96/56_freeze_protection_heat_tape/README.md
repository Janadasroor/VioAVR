# 56: Pipe Freeze-Protection Heat-Tape Controller with Broken-Sensor Failsafe

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **Sensor**: `TMP36`-style output (`0.50 V` at `0 °C`, `10 mV/°C`) routed to `ADC0` (`channel=16`).
- **Thermal Plant**: Outdoor ambient drops from `+15 °C` to `-10 °C` (`3–4 ms`, held through `16 ms`); pipe thermal RC node (`R_loss = 1 kΩ`, `C_pipe = 1 µF`) tracks ambient unless the `24 V` heat-tape relay (`PB0` / `do8`) energizes (`+25 °C` rise).
- **Firmware (`firmware.c`)**: Hysteresis thermostat (`ON < 3.0 °C`, `OFF > 6.0 °C`) keeping the pipe above freezing (`> 0 °C` / `> 0.50 V`), plus broken-sensor failsafe (`< 0.10 V` or `> 2.00 V` forces heater ON and raises fault LED on `PB1` / `do9`).

## Build & Run
```bash
make all
make sim
```
