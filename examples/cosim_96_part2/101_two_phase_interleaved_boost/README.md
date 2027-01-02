# 101 — Two-Phase 180°-Interleaved Boost Converter (12V → 24V @ 2A)

Real-world VioAVR + VioMATRIXC co-simulation of a **two-phase 180°-interleaved boost converter** regulated by an **ATmega328P @ 16 MHz**.

## Topology & Control

- **Input**: 12 V DC (`V_in`)
- **Phase 1**: `L1 = 100 uH` (0.05 Ω DCR), `S_sw1` driven by Timer1 `OC1A` (`PB1` / `do9`), Schottky diode `D_1`
- **Phase 2**: `L2 = 100 uH` (0.05 Ω DCR), `S_sw2` driven 180° out of phase by Timer1 `OC1B` (`PB2` / `do10`), Schottky diode `D_2`
- **Output**: `C_out = 100 uF` (0.03 Ω ESR) + `R_load = 12 Ω` (2.0 A @ 24.0 V)
- **Feedback**: `70 kΩ / 10 kΩ` divider (`Vout / 8`) → `ADC0` (`PC0`, `channel=16`, `chip=0`) via `avr_adc_bridge.cm`
- **PWM**: Timer1 Mode 10 (Phase-Correct PWM, `ICR1 = 200`, prescaler = 1 → 40 kHz per phase, 80 kHz effective ripple frequency). `OC1A` non-inverting (0°), `OC1B` inverting with `OCR1B = ICR1 - duty` (180°).
- **Regulation**: Fixed-point PI loop (`KP_Q8 = 8`, `KI_Q8 = 1`) with nominal feedforward (`DUTY_FF = 104`), soft-start ramp, conditional anti-windup, and `±1` tick duty slew-rate limiting.

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 2u 10m 0 4u uic`, window `6m..10m`)

| Metric | Value |
|---|---|
| `vout_avg` | `23.0456 V` |
| `vout_ripple` (`vout_max - vout_min`) | `0.3876 V` (`22.8431 V` .. `23.2307 V`) |
| `il1_avg` | `2.03096 A` (`il1_max = 3.16424 A`) |
| `il2_avg` | `1.83794 A` (`il2_max = 2.74450 A`) |
| `firmware.hex` | `1785` bytes |

Note: At `step=1e-6`, the 16 MHz Timer1 edge resolution (62.5 ns) is quantized to 1 µs ticks, causing the small steady-state phase current difference (~0.19 A) and slight offset below the 24.0 V target.
