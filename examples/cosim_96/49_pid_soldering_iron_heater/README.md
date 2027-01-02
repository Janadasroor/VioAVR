# 49 — Closed-Loop PID Soldering Iron Heater

VioAVR + VioMATRIXC closed-loop co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **Heater Stage**: 24 V supply → `8 Ω` heater (`72 W` peak) → low-side `SW_MOS` driven by Timer1 20 kHz phase-correct PWM on `PB1` (`OC1A`, `do9`).
- **Thermal Plant**: Scaled RC analogy (`1 V = 100 °C`, `T_amb = 25 °C / 0.25 V`, `R_th = 10 Ω`, `C_th = 200 µF`, `τ = 2.0 ms`) driven by instantaneous heater power `B_pwr`, with a `25 W` cold solder-joint disturbance pulse at `t = 10.0–11.2 ms`.
- **Feedback & Control**: K-type thermocouple amplifier (`10 mV/°C`, `3.50 V` @ `350 °C`) into `avr_adc_bridge(channel=16 chip=0)` → ADC0 (`PC0`). Q8 fixed-point PID controller with conditional anti-windup regulates tip temperature to `350 °C` (`717` counts). Heartbeat on `PB3`.

## Build & Run
```bash
make all
make sim
```
