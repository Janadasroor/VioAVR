# Example 177: CubeSat EPS Solar Battery Charge Regulator & Eclipse Shedding

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of a **CubeSat Electrical Power System (EPS)** regulating an `8.4 V` 2S Li-Ion bus in sunlight and shedding non-critical payload during orbital eclipse.

## Architecture

- **Solar Array:** `V_pv = 16.0 V` in sunlight (`0..6 ms`), stepping down to `0.0 V` during eclipse (`6..12 ms`).
- **Buck BCR:** `SW_BCR` on `PB1` (`OC1A`/`do9`, Timer1 Fast PWM Mode 14, `ICR1 = 255` -> `62.5 kHz`), freewheeling Schottky diode, `L = 100 µH`, `C_bus = 100 µF`.
- **Backup Battery:** `7.8 V` 2S Li-Ion pack (`1.5 Ω` internal resistance + Schottky OR-ing diode) supporting the bus during eclipse.
- **Loads:** Critical avionics (`40 Ω`, always on) + non-critical payload (`12 Ω`, switched by `SW_PAY` on `PB0`/`do8`).
- **Feedback:**
  - `ADC0` (`PC0`, `channel=16`): `V_bus / 3.0` (`8.40 V -> 2.80 V`, `7.40 V -> 2.47 V`)
  - `ADC1` (`PC1`, `channel=17`): `V_pv / 4.0` (`16.0 V -> 4.00 V`)
- **Status:** `PB2` (`do10`, `SAFE_MODE`) asserts HIGH once payload is shed.

## Firmware (`firmware.c`)

- Fixed-point Q10 PI controller regulates `V_bus` to `8.40 V` (`ADC_BUS_TARGET = 573`) in sunlight with payload ON.
- During eclipse, once `V_bus < 7.40 V` (`505` counts) and `V_pv < 4.00 V` (`205` counts) for `6` consecutive samples (after startup blanking), firmware latches `SAFE_MODE` HIGH, disables the BCR, and opens `SW_PAY` to preserve avionics.

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results

| Window | Mode | `V_bus` (avg) | `sw_pay` (avg) | `safe_mode` (avg) |
|---|---|---|---|---|
| `3.0 ms – 5.5 ms` | Sunlight | `8.39634 V` | `5.0 V` | `0.0 V` |
| `8.0 ms – 11.5 ms` | Eclipse | `7.19572 V` | `0.0 V` | `5.0 V` |

`ngspice` exit code: `0` (`20272` rows).
