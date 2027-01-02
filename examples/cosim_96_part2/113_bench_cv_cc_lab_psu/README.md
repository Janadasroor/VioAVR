# Example 113: Programmable Bench Lab Power Supply (12.0V CV / 1.0A CC Auto-Crossover)

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of a **programmable bench lab power supply** with seamless **12.0 V Constant-Voltage (CV) / 1.0 A Constant-Current (CC)** auto-crossover.

## Architecture

- **Input:** `20 V` DC supply
- **Buck Stage:** High-side switch (`SW` on `PB1`/`OC1A`/`do9`, Timer1 Fast PWM Mode 14, `TOP = ICR1 = 255` -> `62.5 kHz`), Schottky freewheel diode (`D_fw`), `L = 100 µH` (`0.05 Ω` DCR), `Cout = 100 µF` (`0.05 Ω` ESR), `Rshunt = 0.2 Ω`.
- **Dynamic Load Step:** `24 Ω` (`0..6 ms`, CV mode ≈ `0.5 A`) stepping to `24 Ω || 8 Ω = 6 Ω` (`6..12 ms`, triggers CC limiting at `1.0 A` and folds `Vout` down to ≈ `6.2 V`).
- **Feedback:**
  - `ADC0` (`PC0`, `channel=16`): `Vfb = Vout / 4.0` (`12.0 V -> 3.00 V`, `ADC_CV_TARGET = 614`)
  - `ADC1` (`PC1`, `channel=17`): `Isense = 2.5 V/A * Iload` (`1.0 A -> 2.50 V`, `ADC_CC_TARGET = 512`)
- **Indicator:** `PB0` (`do8`, `CC_MODE`) asserts HIGH when the CC loop dominates (`duty_cc < duty_cv`).

## Firmware (`firmware.c`)

- Runs dual fixed-point Q10 PI loops (`CV` and `CC`) with minimum-duty selection (`duty = min(duty_cv, duty_cc)`).
- Conditional anti-windup on the active loop and tracking clamp on the inactive integrator prevent windup overshoot across CV/CC crossover.

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results

| Window | Mode | `vout` (avg) | `iload` (avg) | `cc_mode` (avg) |
|---|---|---|---|---|
| `3.0 ms – 5.5 ms` (`24 Ω`) | CV | `11.9179 V` | `0.492488 A` | `0.3747 V` |
| `9.0 ms – 11.8 ms` (`6 Ω`) | CC | `6.25373 V` | `1.00684 A` | `5.0000 V` |

`ngspice` exit code: `0` (`37026` rows).
