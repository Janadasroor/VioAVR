# 18: 4-Quadrant Brushed DC Motor Drive with Regenerative Braking

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz driving a 4-switch H-bridge with bipolar 20 kHz PWM and regenerative braking.

## Overview
- **Power stage (`circuit.cir`)**: 24 V supply with blocking diode `D_bus` and 1000 µF bus cap (`vbus`), 4-switch H-bridge driven by `PB1` (`do9`, Leg A) and `PB2` (`do10`, Leg B) with freewheeling diodes.
- **Motor model**: `Ra=1.0 Ω`, `La=1 mH`, `Ke=Kt=0.06`, `C_j=2e-5 F`, `R_b=5 kΩ`.
- **Control (`firmware.c`)**: PI speed loop reading PWL speed command on `ADC0` (`channel=16`, +200 rad/s for 0–8 ms, −150 rad/s for 8–18 ms) and tach feedback on `ADC1` (`channel=17`, centered at 2.5 V).

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
