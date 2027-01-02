# 27: Solar PV Panel Buck MPPT Controller (Perturb & Observe)

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC closed-loop co-simulation of a **solar PV panel buck MPPT controller using Perturb & Observe (P&O)**.

## Architecture
- **PV Array**: Behavioral single-diode string model (`Isc=2.5 A`, `Voc≈21.6 V`, `Vmpp≈17.5 V`, `Pmpp≈38 W`), `C_pv = 47 µF`, and `0.2 Ω` shunt resistor.
- **Power Stage**: 40 kHz buck converter driven by `PB1` (`OC1A`/`do9`) feeding a 12 V battery bus (`12 V + 0.2 Ω`).
- **Sensing**: `V_pv/6` into `ADC0` (`channel=16`) and `I_pv` (`1 V/A`) into `ADC1` (`channel=17`).
- **Firmware (`firmware.c`)**: Samples `V_pv` and `I_pv` every 0.5 ms (20 PWM cycles), computes `P = V * I`, and perturbs buck duty (`2%` step, clamped `20%..92%`) to track the maximum power point.

## Files
- `firmware.c` — AVR C P&O MPPT firmware
- `firmware.elf` / `firmware.hex` — Compiled ATmega328P binaries
- `circuit.cir` — SPICE netlist and transient measurement script (`.tran 2u 12m 0 4u`)
- `.spiceinit` — Relative code-model loader
- `Makefile` — Build and simulation targets

## Build & Run
```bash
make all
make sim
```
