# 24: 12V 4-Wire PC/Server Cooling Fan Thermal PWM + Tachometer Controller

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **PWM Output**: 25 kHz Intel 4-wire fan PWM on `PB1` (`OC1A` / `do9`), linearly ramping duty cycle from **25% → 95%** (`OCR1A`: `160` → `608`, `ICR1 = 639`).
- **Thermal Feedback**: 10 kΩ pull-up + 10 kΩ NTC (`B = 3950 K`) divider driven by a PWL temperature ramp (`30 °C → 75 °C` over `15 ms`), routed to `ADC0` (`PC0`) via `avr_adc_bridge(channel=16 chip=0)`.
- **Fan & Tachometer**: 12 V fan motor model whose effective voltage/speed tracks filtered PWM duty, driving a 2-PPR open-collector tachometer (`S_tach` pulled up to 5 V, time-scaled to `100 × v(fan_spd)` Hz so multiple pulses occur within the 15 ms window) into `PD2`/`INT0` (`di26` via `adc_bridge`).
- **Status Indicator**: `INT0` falling-edge ISR counts tachometer pulses and asserts the Fan-OK LED on `PB0` (`do8`) once pulses are confirmed.

## Build & Run
```bash
make all
make sim
```
