# 86: Automotive Power Window Anti-Pinch Auto-Reverse

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of a 12 V H-bridge power window controller with startup inrush blanking and anti-pinch auto-reverse.

## Architecture
- **H-Bridge & DC Motor (`circuit.cir`)**: 12 V H-bridge (`PB0` / `do8` UP, `PB1` / `do9` DOWN) driving a DC motor (`R_a = 1.5 Ω`, `L_a = 1 mH`, `K_e = K_t = 0.06`, `J = 10⁻⁵ kg·m²`, `B = 2×10⁻⁴ Nm/(rad/s)`) through a `0.2 Ω` low-side current shunt. Obstruction torque `T_pinch = 0.25 Nm` applied at `t = 5 ms` (`5..6 ms`).
- **MCU (`firmware.c`)**: Samples `ADC0` (`PC0`, `channel=16`) every `100 µs` via Timer0 CTC. After a `4.0 ms` startup inrush blanking window, detects `I > 4.0 A` (`ADC > 164`), reverses H-bridge to `DOWN` for `3.0 ms`, and latches `PINCH_TRIP` (`PB2` / `do10`).

## Build & Simulate
```sh
make
make sim
```
