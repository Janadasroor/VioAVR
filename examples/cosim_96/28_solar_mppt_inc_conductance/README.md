# 28 — Solar PV Boost MPPT Controller (Incremental Conductance)

VioAVR + VioMATRIXC closed-loop co-simulation of a **Solar PV Boost MPPT** controller using **Incremental Conductance** (`dI/dV + I/V = 0` via integer cross-multiplication `dI*V + I*dV`) on an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — 40 kHz Timer1 Fast PWM on `PB1`/`OC1A` (`do9`), `ADC0` (`V_pv/4`), `ADC1` (`I_pv` @ 1 V/A), boxcar averaging, and cross-multiplication Incremental Conductance MPPT tracker.
- `circuit.cir` — Behavioral PV panel (`Voc = 14 V`, `Isc = 2.0 A`, `Vmpp ≈ 11.2 V`, `Pmpp ≈ 20.2 W`), `0.2 Ω` shunt, `47 uF` input capacitor, `100 uH` boost stage into a `24 V` DC bus, `avr_adc_bridge` channels 16 and 17.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
