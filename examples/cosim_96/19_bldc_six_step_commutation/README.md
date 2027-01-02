# 19: 3-Phase BLDC Motor Six-Step Trapezoidal Commutation Drive

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC closed-loop co-simulation of a **24 V 3-phase BLDC motor with six-step Hall-sensored trapezoidal commutation**.

## Architecture
- **Hall Sensors**: Three 120° phase-shifted signals (`H_A`, `H_B`, `H_C`) generated from electrical rotor angle `theta_e` feed `PD2`/`PD3`/`PD4` (`di26`/`di27`/`di28`) via `adc_bridge`.
- **Firmware (`firmware.c`)**: Decodes the 6 unique Hall sectors (`5, 1, 3, 2, 6, 4`) and drives 6 gate signals on `PORTB` (`UH/UL = PB0/PB1`, `VH/VL = PB2/PB3`, `WH/WL = PB4/PB5`) with Timer0 ~7.8 kHz 75%-duty PWM chopping on the active high-side switch.
- **Power Stage & Motor**: 24 V 3-phase inverter with anti-parallel freewheeling diodes driving a Y-connected RL (`1.0 Ω`, `0.5 mH`) + trapezoidal back-EMF (`Ke=0.05 V/(rad/s)`, 2 pole pairs) motor coupled to mechanical inertia `C_j = 20 µF` (`J = 2e-5 kg·m²`).

## Files
- `firmware.c` — AVR C Hall-decoded six-step commutation firmware
- `firmware.elf` / `firmware.hex` — Compiled ATmega328P binaries
- `circuit.cir` — SPICE netlist and transient measurement script (`.tran 5u 15m 0 10u`)
- `.spiceinit` — Relative code-model loader
- `Makefile` — Build and simulation targets

## Build & Run
```bash
make all
make sim
```
