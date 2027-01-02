# Example 121: Quadcopter Pitch-Axis Dual-Motor Thrust Mixer & Attitude Stabilizer

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of a **quadcopter pitch-axis attitude stabilizer** using a dual-motor differential thrust mixer to reject a wind-gust disturbance torque.

## Architecture

- **Actuators:** Timer1 Fast PWM Mode 14 (`ICR1 = 1599`, `10 kHz`) on `PB1` (`OC1A`/`do9`, Front Motor `M_F`) and `PB2` (`OC1B`/`do10`, Rear Motor `M_R`), filtered via `1 kΩ` / `150 nF` RC networks (`mf_thrust`, `mr_thrust`, `2.5 V` = 50% hover).
- **2nd-Order Pitch Plant:**
  - Rotational velocity `omega`: `tau = 1 ms` (`1 kΩ` / `1 µF`), driven by `2 * (M_R - M_F) + gust`.
  - Pitch angle `theta`: centered at `2.50 V` (`0°` level hover), clamped into `0.05..4.95 V` for `ADC0` (`PC0`, `channel=16`).
- **Disturbance:** `+3.0 V` nose-up wind-gust torque pulse from `10 ms` to `13 ms`.

## Firmware (`firmware.c`)

- Runs a 5 kHz fixed-point Q8 PID attitude loop (`KP_Q8 = 1024`, `KI_Q8 = 48`, `KD_Q8 = 1536`) targeting `ADC_TARGET = 512` (`2.50 V` level).
- Differential mixer outputs `M_F = base - u`, `M_R = base + u` around 50% hover (`BASE_THROTTLE = 800`).

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results

| Window | Metric | Value |
|---|---|---|
| `4.0 ms – 9.5 ms` (pre-gust) | `theta_pre` | `2.5002 V` |
| `10.0 ms – 18.0 ms` (gust peak) | `theta_peak` | `3.76862 V` |
| `10.5 ms – 13.5 ms` (gust fight) | `M_F` / `M_R` | `3.43368 V` / `1.60769 V` |
| `22.0 ms – 30.0 ms` (recovered) | `theta_rec` | `2.48658 V` |
| `22.0 ms – 30.0 ms` (recovered) | `M_F` / `M_R` | `2.54303 V` / `2.69717 V` |

`ngspice` exit code: `0` (`12782` rows).
