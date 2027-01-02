# Example 153: Myoelectric EMG Prosthetic Hand Controller

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of a **myoelectric prosthetic hand controller** that rectifies and smooths a surface EMG muscle burst to drive a proportional finger actuator.

## Architecture

- **Analog Front End:**
  - Simulated `200 Hz` surface EMG burst (`2.0 mVpk` during flex `5..14 ms`, quiet rest `0..5 ms` and `14..20 ms`).
  - Instrumentation amplifier (`G = 2000×`), full-wave precision rectifier (`abs`), and RC envelope detector (`1 kΩ` / `1 µF`, `tau = 1.0 ms`).
  - Smoothed envelope `v_env` feeds `ADC0` (`PC0`, `channel=16`).
- **Actuator & Status:**
  - `PB1` (`OC1A`/`do9`): Timer1 Fast PWM Mode 14 (`ICR1 = 1599`, `10 kHz`), filtered via `1 kΩ` / `470 nF` into proportional grip command `v_grip`.
  - `PB0` (`do8`, `FLEX_ACTIVE`): asserted HIGH during active muscle contraction.

## Firmware (`firmware.c`)

- Applies baseline deadband (`ENV_DEADBAND = 102`, ≈ `0.50 V`) with release hysteresis (`ENV_HYST = 20`, ≈ `0.10 V`).
- Maps envelope amplitudes above deadband linearly up to `ENV_FULL_SCALE = 520` (≈ `2.54 V`) onto `0..100%` actuator PWM duty cycle.

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results

| Window | Phase | `v_env` (avg) | `v_grip` (avg) | `flex_active` (avg) |
|---|---|---|---|---|
| `1.0 ms – 4.5 ms` | Rest | `0.0726579 V` | `0.0000 V` | `0.0 V` |
| `8.0 ms – 13.5 ms` | Flex | `2.48930 V` | `4.41695 V` | `5.0 V` |
| `17.0 ms – 20.0 ms` | Release | `0.117755 V` | `0.00985019 V` | `0.0 V` |

`ngspice` exit code: `0` (`3423` rows).
