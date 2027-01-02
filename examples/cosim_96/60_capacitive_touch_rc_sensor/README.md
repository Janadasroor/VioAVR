# 60 — RC Charge-Time Capacitive Touch Button Sensor

VioAVR + VioMATRIXC co-simulation of an **RC charge-time capacitive touch sensor** detecting a finger touch (`4 ms .. 8 ms`) on an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Discharges pad via `PB0` (`do8`), measures charge time to threshold on `PD2` (`di26`) using Timer1 (16 MHz), and asserts `TOUCH_DETECT` on `PB1` (`do9`).
- `circuit.cir` — `100 kΩ` charge resistor, `1.0 nF` base pad (`tau = 100 us`), switched `1.5 nF` finger capacitance (`tau = 250 us`) during `4..8 ms`, `adc_bridge` on `di26`, and `dac_bridge` on `do8`/`do9`.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
