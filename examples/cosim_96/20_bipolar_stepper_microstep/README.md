# 20 — Bipolar Stepper Motor Dual-H-Bridge Sine/Cosine Microstepping Drive

VioAVR + VioMATRIXC co-simulation of a **16-microstep sine/cosine** bipolar stepper motor drive at **200 electrical Hz** (5 ms/cycle) powered by two **12 V H-bridges** and an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Timer1 Fast PWM (`ICR1 = 639`, 25 kHz) on `PB1`/`OC1A` (`do9`, Phase A) and `PB2`/`OC1B` (`do10`, Phase B) with direction pins `PB0` (`do8`) and `PB3` (`do11`); exact 200 Hz phase accumulator stepping a 16-entry signed sin/cos LUT.
- `circuit.cir` — Dual slow-decay 12 V H-bridges driving `R = 4 Ω`, `L = 2 mH` Phase A/B coils with RMS, peak, and quadrature timing measurements.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
