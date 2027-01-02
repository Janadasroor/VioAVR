# 04 — 9–18V → 12V SEPIC Wide-Input Automotive Regulator

VioAVR + VioMATRIXC closed-loop co-simulation of an automotive SEPIC DC-DC converter regulated to **12.0 V** across a wide **9 V → 18 V** input transient using an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Timer1 Fast PWM (`PB1`/`OC1A`, 50 kHz), `ADC0` (`PC0`) sampling `Vout/4`, fixed-point PI controller with conditional-integration anti-windup.
- `circuit.cir` — PWL input (9 V → 18 V at 5 ms), SEPIC power stage (`L1 = L2 = 100 uH`, `C_couple = 22 uF`, `SW_MOS`, Schottky diode, `Cout = 100 uF` + 50 mΩ ESR, 24 Ω load), 30k/10k divider to `avr_adc_bridge(channel=16 chip=0)`, `dac_bridge` on `do9`.
- `.spiceinit` — Relative loads for VioMATRIXC code models and `avr_adc_bridge.cm`.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
