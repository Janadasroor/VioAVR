# 39: Differential Current Ground-Fault (GFCI / RCD) Trip Detector

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of a differential-current ground-fault interrupter.

## Hardware Overview
- **AC Circuit**: `24 Vrms / 100 Hz` source → breaker switch (`PB0` / `do8`, normally closed) → `24 Ω` load (`1 A rms`)
- **Ground Fault**: At `t = 6 ms`, a `240 Ω` (`100 mA rms`) fault connects Line to Earth (bypassing Neutral)
- **Differential CT**: Behavioral `20 V/A × |I_line - I_neutral|` (clamped to `5 V`) → `avr_adc_bridge(channel=16 chip=0)` (`ADC0` / `PC0`)
- **Trip Latch LED**: Driven by `PB1` (`do9`)

## Firmware (`firmware.c`)
- Monitors `ADC0`; flags samples with `I_diff > 30 mA` (`> 0.6 V`, `ADC > 123`)
- After 3 consecutive fault samples (~156 µs), opens `PB0` breaker and latches `PB1` TRIP LED

## Build & Run
```bash
make
make sim
```
