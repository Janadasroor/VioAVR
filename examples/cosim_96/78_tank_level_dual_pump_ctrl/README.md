# 78: Industrial Fluid Tank Level Dual-Pump Lead/Lag Controller

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of a dual-pump lead/lag controller preventing overflow during a high-inflow surge.

## Architecture
- **Tank Plant (`circuit.cir`)**: `C_tank = 200 µF` (`0..5 V` = `0..100%`, `IC = 2.5 V = 50%`). Inflow steps from `40 mA` to `140 mA` at `t = 5 ms`. Lead Pump 1 (`PB0` / `do8`) discharges `80 mA`; Lag Pump 2 (`PB1` / `do9`) discharges `100 mA`.
- **MCU (`firmware.c`)**: Polls `ADC0` (`PC0`, `channel=16`) with hysteresis — Lead Pump 1 ON `> 60%` (`3.0 V`), OFF `< 40%` (`2.0 V`); Lag Pump 2 ON `> 78%` (`3.9 V`), OFF `< 65%` (`3.25 V`).

## Build & Simulate
```sh
make
make sim
```
