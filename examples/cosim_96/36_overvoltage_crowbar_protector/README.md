# 36 — Fast Overvoltage Crowbar & Series Disconnect Protection Circuit

VioAVR + VioMATRIXC closed-loop co-simulation of a fast **5 V overvoltage protection circuit** with a series disconnect switch (`PB0`) and shunt crowbar clamp (`PB1`) responding to a sudden **12 V surge** at `t = 4 ms` on an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Fast `ADC0` polling (`1 MHz` ADC clock) of `V_load/3`; on `V_load > 5.8 V`, atomically opens `PB0` (`do8`) and fires crowbar `PB1` (`do9`).
- `circuit.cir` — `5 V → 12 V` PWL surge at `4 ms` (`1 Ω` source impedance), series disconnect (`SW_SER`), shunt crowbar (`SW_CROW`), `100 uF` / `25 Ω` load, `20k/10k` divider to `avr_adc_bridge(channel=16 chip=0)`.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
