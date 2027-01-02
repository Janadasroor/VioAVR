# Example 103: High-Efficiency Synchronous Boost Converter (12V to 24V)

Closed-loop 12V-to-24V synchronous boost converter co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **MCU**: ATmega328P @ 16 MHz (`step=1e-6` in `d_cosim`)
- **PWM**: Timer1 Mode 10 phase-correct PWM (`ICR1 = 400`, 20 kHz, 50 µs period)
  - `PB1` (`OC1A` / `do9`, non-inverting) drives low-side main switch `SW_LS`
  - `PB2` (`OC1B` / `do10`, inverting) drives high-side synchronous rectifier `SW_HS`
  - **Dead-time**: 16 timer ticks (**1.0 µs**) per switching edge with atomic non-overlapping `OCR1A`/`OCR1B` updates to prevent shoot-through
- **Power Stage**:
  - `Vin = 12 V` DC -> `L1 = 100 µH` (`DCR = 0.03 Ω`)
  - `SW_LS` / `SW_HS`: `Ron = 0.025 Ω`, `Roff = 1 MΩ`, parallel body diodes `D_ls` / `D_hs`
  - `Cout = 100 µF` (`ESR = 0.03 Ω`), `R_load = 24 Ω` (1.0 A @ 24 V = 24 W)
- **Feedback & Control**:
  - 70k / 10k divider (`Vfb = Vout / 8`, 24.0 V -> 3.00 V -> 614 ADC counts @ AVcc = 5.0 V)
  - `A_adc0 vfb adc_dummy adc_m` (`avr_adc_bridge(channel=16 chip=0)`) + `R_adc_dummy 1k`
  - Fixed-point Q10 PI controller (`KP = 24`, `KI = 2`) with conditional-integration anti-windup

## Files

- `firmware.c` — ATmega328P C firmware (`F_CPU = 16000000UL`)
- `circuit.cir` — SPICE power stage, bridges, `A_avr` co-simulation instance, `.tran 2u 10m 0 4u uic`, and steady-state measurements
- `.spiceinit` — Relative codemodel loader for VioMATRIXC and `avr_adc_bridge.cm`
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice -b circuit.cir`

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics (`6m..10m`)

| Metric | Value |
| --- | --- |
| `vout_avg` | **23.81 V** |
| `vout_min` / `vout_max` | 23.21 V / 24.25 V |
| `vout_ripple` | **1.05 V** |
| `il_avg` | 2.01 A |
| `pin_avg` | 24.11 W |
| `pout_avg` | 23.62 W |
| `eff_pct` | **97.95%** |
