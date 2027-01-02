# 14 — 48V↔12V Bidirectional Dual Active Bridge (DAB) DC-DC Converter

VioAVR + VioMATRIXC closed-loop co-simulation of a **48 V ↔ 12 V** Single-Phase-Shift (SPS) Dual Active Bridge DC-DC converter running at **25 kHz** on an **ATmega328P @ 16 MHz**.

## Files
- `firmware.c` — Timer1 CTC Mode 12 (`ICR1 = 319`) generating 50% square waves on `PB1` (`OC1A`, primary H-bridge) and `PB2` (`OC1B`, secondary H-bridge) with MCU-controlled phase shift regulated by a fixed-point PI loop with anti-windup sampling `ADC0` (`Vout/4`).
- `circuit.cir` — 48 V primary bus, complementary primary/secondary H-bridges, 4:1 coupled transformer (`Lp = 400 uH`, `Ls = 25 uH`, `K = 0.99`), series energy-transfer inductor `Lt = 15 uH`, `220 uF` (`IC = 8 V`) output capacitor, `12 Ω` load, `30k/10k` divider to `avr_adc_bridge(channel=16 chip=0)`.
- `.spiceinit` — Relative code model loads.
- `Makefile` — Builds `firmware.elf` / `firmware.hex` and runs `ngspice`.

## Build & Run
```bash
make all
make sim
```
