# Example 145: EV High-Voltage Battery Precharge & Main Contactor Sequencer

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of an **inrush-safe 400 V EV battery precharge and main contactor sequencer**.

## Architecture

- **HV Pack:** `400.0 V` DC (`V_bat`)
- **Precharge Path:** `SW_PRE` (`PB0`/`do8`, `Ron = 0.05 Ω`) in series with `R_pre = 47 Ω` (limits peak inrush to ≈ `8.5 A`).
- **Main Path:** `SW_MAIN` (`PB1`/`do9`, `Ron = 0.05 Ω`).
- **Inverter DC-Link:** `C_bus = 200 µF` (`IC = 0`) with `R_inv = 2 kΩ` bleed/idle load (`tau ≈ 9.2 ms`).
- **Feedback:** `V_bus / 100` (`99 kΩ` / `1 kΩ` divider) into `ADC0` (`PC0`, `channel=16`).
- **Status:** `PB2` (`do10`, `HV_READY`) asserted HIGH after make-before-break transition completes.

## Firmware (`firmware.c`)

1. Starts safely with all contactors open for `200 µs`.
2. Closes `SW_PRE` and polls `ADC0` until `V_bus >= 360 V` (90% of pack -> `ADC >= 737`).
3. Closes `SW_MAIN`, holds a `200 µs` make-before-break overlap, opens `SW_PRE`, and asserts `HV_READY`.

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results

| Metric | Value |
|---|---|
| `ipre_peak` | `8.50159 A` |
| `t_pre_close` | `0.205184 ms` |
| `t_main_close` | `23.5596 ms` |
| `t_hv_ready` | `23.7572 ms` |
| `vbus_final` (`24m..25m`) | `399.990 V` |
| `pre_final` / `hv_ready` (`24m..25m`) | `0.0 V` / `5.0 V` |

`ngspice` exit code: `0` (`2592` rows).
