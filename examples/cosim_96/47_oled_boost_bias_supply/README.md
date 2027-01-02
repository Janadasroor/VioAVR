# 47: Dual-Rail OLED Display Bias Supply (+12V ELVDD & -5V ELVSS) Controller

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of a dual-rail OLED bias power supply from a 3.7 V battery.

## Hardware Overview
- **ELVDD (+12.0 V Boost)**: `L1 = 47 uH`, `PB1` (`OC1A` / `do9` @ 62.5 kHz), `R_load = 240 Ω` (`50 mA`), `1/4` divider → `ADC0` (`ch16`)
- **ELVSS (-5.0 V Inverting Buck-Boost)**: `L2 = 47 uH`, `PB2` (`OC1B` / `do10` @ 62.5 kHz), `R_load = 100 Ω` (`50 mA`), level-shifted (`2.5 + 0.3 × V_elvss`) → `ADC1` (`ch17`)

## Firmware (`firmware.c`)
- Timer1 Fast PWM 8-bit Mode 5 (**62.5 kHz**) on both `OC1A` and `OC1B`
- Dual independent fixed-point PI loops with anti-windup clamping (`MAX_DUTY = 200 / 256`)

## Build & Run
```bash
make
make sim
```
