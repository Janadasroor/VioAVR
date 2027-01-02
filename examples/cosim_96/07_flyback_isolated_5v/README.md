# 07: 24V → 5.0V Isolated Flyback Converter with RCD Snubber & Regulation

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of a closed-loop isolated flyback converter.

## Hardware Overview
- **Input**: 24 V DC
- **Transformer**: `Lp = 200 uH`, `Ls = 22 uH`, `K1 = 0.985` (opposite dot polarity for flyback)
- **Primary Clamp**: RCD snubber (`D_FAST`, `10kΩ`, `10 nF`) across `Lp`
- **Switch**: Low-side `SW_MOS` driven by `PB1` (`OC1A` / `do9`) via `dac_bridge`
- **Secondary**: Schottky rectifier (`D_SCHOTTKY`), `220 uF` output cap (`50 mΩ` ESR), `10 Ω` load (`0.5 A` @ `5.0 V`)
- **Feedback**: `10k / 10k` divider (`Vout / 2`) → `avr_adc_bridge(channel=16 chip=0)` → `PC0` (`ADC0`)

## Firmware (`firmware.c`)
- Timer1 Fast PWM (Mode 14, `ICR1 = 319`) at **50 kHz** on `PB1` (`OC1A`)
- ADC0 sampling `Vout/2` (target `512` ≈ `2.5 V` → `5.0 V` output)
- Soft-start ramp + fixed-point PI controller with anti-windup
- Max duty clamped to **45%** (`144 / 320` ticks) to prevent core saturation

## Build & Run
```bash
make
make sim
```
