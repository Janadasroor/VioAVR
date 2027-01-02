# 30: 2-Cell Active Inductive Charge-Shuttle Battery Balancer

Closed-loop VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of a 2-cell active inductive buck-boost charge-shuttle battery equalizer.

## Architecture
- **Cells**: Two scaled Li-Ion cells (`C_top = 1 mF` `IC=4.15 V`, `C_bot = 1 mF` `IC=3.65 V`, initial `500 mV` imbalance).
- **Inductive Shuttle**: `L_bal = 100 µH` connected to cell midpoint `vmid`, switched between `vpack` (`S_top`/`D_top`, `PB1`/`do9`) and `GND` (`S_bot`/`D_bot`, `PB2`/`do10`) at `~30 kHz` (Timer1 Mode 10, `ICR1 = 267`).
- **Control (`firmware.c`)**: `ADC0` (`ch 16`) samples `V_bot`, `ADC1` (`ch 17`) samples differential `V_top`. When `|V_top - V_bot| > 20 mV`, the higher cell's switch pulses at `~45%` duty to shuttle energy losslessly into the lower cell.

## Build & Run
```sh
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
