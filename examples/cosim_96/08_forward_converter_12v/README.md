# 08: 48V→12V Telecom Forward Converter with Demagnetization Reset Winding

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **Topology**: Single-switch forward converter with 3-winding transformer (`Lp = 400 uH`, `Lr = 400 uH` 1:1 demagnetization reset winding clamped to the 48V bus via `D_reset`, `Ls = 100 uH` 2:1 secondary, `K = 0.99`).
- **Power Stage**: Low-side switch `SW_MOS` driven by `PB1` (`OC1A` / `do9`), forward & freewheeling Schottky diodes, `100 uH` output choke, `100 uF` output capacitor, and `12 Ω` load (1 A @ 12 V).
- **Feedback**: `30 kΩ / 10 kΩ` divider (`Vout / 4`) routed to `ADC0` (`PC0`) via `avr_adc_bridge(channel=16 chip=0)`.
- **Firmware (`firmware.c`)**: 50 kHz Timer1 Fast PWM (`ICR1 = 319`), soft-start ramp, fixed-point PI compensator with anti-windup, and strict `< 45%` duty-cycle clamp (`OCR1A <= 142`, i.e. 44.375%) for 1:1 reset-winding flux balance.

> **Note on turns ratio vs. duty clamp**: With `Vbus = 48 V`, 2:1 turns ratio (`V_sec_pk ≈ 24 V`), and the strict `< 45%` duty clamp (`44.375%`), the ideal CCM ceiling is `24 V × 0.44375 ≈ 10.65 V` minus Schottky diode drops (regulated/clamped near ~10 V).

## Build & Run
```bash
make all
make sim
```
