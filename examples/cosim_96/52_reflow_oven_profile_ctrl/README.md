# 52 — SMD Solder Reflow Oven Multi-Stage Profile Controller

VioAVR + VioMATRIXC closed-loop co-simulation of a time-compressed (16 ms) **4-stage lead-free SMD reflow oven** (`Preheat → Soak → Reflow → Cool`) on an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Timer1 25 kHz Fast PWM heater (`PB1`/`OC1A`, `do9`), cooling fan (`PB0`, `do8`), `ADC0` thermocouple sampling (`1 V = 100 °C`), and PI profile tracker.
- `circuit.cir` — First-order thermal plant (`2 uF`, `1 kΩ` ambient loss to `0.25 V = 25 °C`), `4 mA` heater, `2 kΩ` active cooling fan switch, and stage measurements.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
