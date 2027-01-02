# Example 97: LLC Resonant Half-Bridge DC-DC Converter (48V to 12V) with Variable-Frequency PFM Regulation

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of a closed-loop **48 V → 12 V LLC resonant half-bridge DC-DC converter** using variable-frequency Pulse Frequency Modulation (PFM) regulation.

## Architecture

- **Input Bus:** 48 V DC
- **Power Stage:** Complementary half-bridge (`SW_HS` on `PB1`/`do9`, `SW_LS` on `PB2`/`do10`) with anti-parallel body diodes and hardware dead-time (`250 ns`).
- **Resonant Tank & Transformer:**
  - Series inductor: `Lr = 15 µH`
  - Resonant capacitor: `Cr = 47 nF` (`fr ≈ 189.6 kHz`)
  - Magnetizing inductor / primary: `Lm = Lp = 60 µH` (`fm ≈ 84.8 kHz`)
  - Center-tapped 2:1 transformer (`Ls1 = Ls2 = 15 µH`, `K = 0.999`)
- **Rectifier & Output:** Full-wave Schottky rectifier (`D_r1`, `D_r2`), `100 µF` output capacitor (`0.05 Ω` ESR), `12 Ω` load (`1.0 A` @ `12 V`).
- **Feedback:** `Vout / 4` divider (`30 kΩ` / `10 kΩ`) feeding ATmega328P `ADC0` (`PC0`, `channel=16`) via `avr_adc_bridge`.

## Firmware (`firmware.c`)

- Timer1 Phase-Correct PWM Mode 10 (`TOP = ICR1`, prescaler = 1) generates complementary 50% duty-cycle gate signals with 250 ns dead-time via dual compare (`OCR1A = ICR1/2 - 2`, `OCR1B = ICR1/2 + 2`).
- Fixed-point Q10 PI controller with soft-start and conditional anti-windup adjusts `ICR1` within `[36, 80]` (`222.2 kHz` to `100.0 kHz`) to regulate `Vout` to `12.0 V` (`Vfb = 3.00 V`, `ADC_TARGET = 614`).

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results (`3.5 ms – 6.0 ms`)

| Metric | Value |
|---|---|
| `vout_avg` | `12.0026 V` |
| `vout_min` | `11.7657 V` |
| `vout_max` | `12.2702 V` |
| `ir_rms` | `0.76198 A` |
| `vfb_avg` | `3.00066 V` |
| `ngspice` exit code | `0` |
