# Example 129: Smart Motorized Window Blinds Controller

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of an automated **smart motorized window blinds controller** with an ambient lux sensor, hysteresis glare detection, position feedback, and stall-safe H-bridge drive.

## Architecture

- **Ambient Lux Sensor (`v_lux` -> `ADC0`, `channel=16`):** Ramps from dim morning `1.0 V` (`0..7.5 ms`) to bright glare `4.0 V` (`8.5..22 ms`).
- **Actuator & Position Sensor (`v_pos` -> `ADC1`, `channel=17`):** H-bridge commands (`PB0`/`do8` = `OPEN`, `PB1`/`do9` = `CLOSE`) integrate blind position `v_pos` (`0.0 V` open to `4.5 V` closed, rate `633 V/s`) with end-stop limit clamping.
- **Status Indicator:** `PB2` (`do10`, `SHADE_ACTIVE`) asserts HIGH while glare protection is active.

## Firmware (`firmware.c`)

- Hysteresis on ambient lux: enters shade mode above `3.00 V` (`614` counts), exits below `2.00 V` (`410` counts).
- Drives `CLOSE` until `v_pos` reaches target `3.80 V` (`778` counts, deadband `8` counts ≈ `0.04 V`), then stops both H-bridge legs cleanly.
- Mutually exclusive `OPEN`/`CLOSE` updates prevent shoot-through, and a `600`-cycle run-time guard prevents motor stall overheating.

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results

| Window | Metric | Value |
|---|---|---|
| `2.0 ms – 7.5 ms` (dim morning) | `pos_before` / `shade_before` | `0.0000 V` / `0.0000 V` |
| Trigger | `t_shade_on` | `8.19503 ms` |
| `9.0 ms – 15.0 ms` (closing) | `pos_closing` | `2.36953 V` |
| `17.0 ms – 21.5 ms` (closed) | `pos_closed` / `shade_closed` | `3.76636 V` / `5.0000 V` |

`ngspice` exit code: `0` (`2271` rows).
