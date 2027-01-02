# 42: Boost Constant-Current LED Backlight String Driver (12V→24V @ 100mA)

VioAVR + VioMATRIXC co-simulation featuring an `atmega328p` @ 16 MHz driving a 7-LED series string at 100 mA constant current with open-LED OVP (>30 V).

## Overview
- **Power stage (`circuit.cir`)**: 12 V supply, 100 µH inductor, 62.5 kHz low-side `SW_LS` on `PB1` (`do9`), Schottky diode, 47 µF output cap, 7-LED series string (`Vf ≈ 22.4 V`) + 10 Ω sense resistor (`1.0 V @ 100 mA`).
- **Sensing**: `I_led` (`10 Ω` shunt) on `ADC0` (`channel=16`), `V_out/8` OVP divider on `ADC1` (`channel=17`).
- **Firmware (`firmware.c`)**: Fixed-point PI current loop regulating `100 mA` with OVP shutdown latch above `30 V` (hysteresis release at `~27.3 V`).

## Build & Run
```bash
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
