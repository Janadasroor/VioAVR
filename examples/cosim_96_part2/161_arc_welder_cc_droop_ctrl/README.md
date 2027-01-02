# Example 161: Inverter DC Arc Welder Constant-Current Droop & Anti-Stick Controller

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of an **inverter DC arc welder** with constant-current (`3.0 A`) arc regulation and automatic stuck-electrode anti-stick current throttling (`1.0 A`).

## Architecture

- **Input:** `48 V` DC link
- **Buck Welding Inverter:** `SW` on `PB1` (`OC1A`/`do9`, Timer1 Fast PWM Mode 14, `TOP = ICR1 = 255` -> `62.5 kHz`), freewheeling Schottky diode, `L = 100 µH` (`0.05 Ω` DCR), `Cout = 47 µF` (`0.05 Ω` ESR), `Rshunt = 0.1 Ω`.
- **Arc Load Step:** Normal arc `4.0 Ω` (`0..6 ms`) stepping to dead-short stuck electrode `4.0 Ω || 0.5714 Ω ≈ 0.50 Ω` (`6..12 ms`).
- **Feedback:**
  - `ADC0` (`PC0`, `channel=16`): `V_arc / 12.0` (`11 kΩ` / `1 kΩ` divider; `6.0 V -> 0.50 V`, `ADC = 102`)
  - `ADC1` (`PC1`, `channel=17`): `I_sense = 0.8 V/A * I_weld` (`3.0 A -> 2.40 V`, `1.0 A -> 0.80 V`)
- **Status:** `PB0` (`do8`, `ANTISTICK`) asserts HIGH when stuck-electrode anti-stick mode latches.

## Firmware (`firmware.c`)

- Fixed-point Q10 PI current controller regulates welding current to `3.0 A` (`ADC_I_NORMAL = 492`).
- After startup blanking (`30` cycles), if `V_arc < 6.0 V` (`102` counts) for `8` consecutive samples, firmware latches `ANTISTICK` HIGH, folds the integrator down, and throttles current target to `1.0 A` (`ADC_I_ANTISTICK = 164`).

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results

| Window | Mode | `I_weld` (avg) | `V_arc` (avg) | `antistick` (avg) |
|---|---|---|---|---|
| `3.0 ms – 5.5 ms` (`4.0 Ω`) | Normal arc | `2.9865 A` | `12.2446 V` | `0.0 V` |
| `8.5 ms – 11.5 ms` (`0.5 Ω`) | Stuck electrode | `1.0363 A` | `0.637556 V` | `5.0 V` |

`ngspice` exit code: `0` (`24825` rows).
