# 71: Guitar Tremolo Effect Pedal (Digital LFO + Analog VCA)

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of a guitar tremolo pedal with depth-controlled sine LFO and behavioral VCA.

## Hardware Overview
- **Guitar Input**: `2 kHz`, `1.0 Vpk` sine wave
- **LFO PWM DAC**: `PB1` (`OC1A` / `do9`) @ `62.5 kHz` → 2-pole RC filter (`1k/100n`, `4.7k/22n`) → clean `100 Hz` sine `V_lfo`
- **Depth Control**: `4.9 V` knob → `ADC0` (`ch16`)
- **VCA Modulator**: `V_out = V_in × (0.2 + 0.8 × V_lfo / 5.0)`

## Firmware (`firmware.c`)
- 32-entry signed sine lookup table updated every `~312 µs` (`~100 Hz` LFO)
- Amplitude scaled live by `ADC0` depth reading

## Build & Run
```bash
make
make sim
```
