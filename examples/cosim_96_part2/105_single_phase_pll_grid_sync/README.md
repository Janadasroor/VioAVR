# Example 105: Single-Phase Software PLL Grid Synchronizer (50 Hz)

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of a **single-phase software PLL grid synchronizer** locking a synthesized SPWM sine reference to a 50 Hz AC grid voltage.

## Architecture

- **Grid Input:** `V_grid = 10 Vpk * sin(2π·50·t)` (50 Hz), level-shifted into `ADC0` (`PC0`, `channel=16`) as `Vfb = 2.5 V + 0.15 * V_grid` (`1.0 V`–`4.0 V`).
- **PLL Output:** `PB1` (`OC1A`, `do9`) generates a 10 kHz Fast PWM Mode 14 (`ICR1 = 1599`) sine-modulated carrier, filtered through a 2-stage RC low-pass filter (`2.2 kΩ` / `100 nF` × 2) and midpoint-referenced to `0 V` as `v_sync`.
- **Lock Indicator:** `PB0` (`do8`, `PLL_LOCK`) asserts HIGH once the moving-average phase error stays below threshold after warmup.

## Firmware (`firmware.c`)

- Runs at `fs = 2 kHz` (every 5 Timer1 overflows, `500 µs`).
- Starts with a `45°` initial phase offset (`PHASE_INIT = 0x20000000UL`) to exercise lock acquisition.
- Multiplicative quadrature phase detector (`x * cos(theta)`) followed by a **20-sample (10 ms) moving-average filter** to cancel the `100 Hz` (`2f`) double-frequency ripple.
- PI loop filter drives a 32-bit NCO phase accumulator (`PHASE_INC_NOM = 107374182UL`).

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results (`50 ms – 80 ms`)

| Metric | Value |
|---|---|
| `t_lock` | `21.6429 ms` |
| `t_grid_zc` | `60.0000 ms` |
| `t_sync_zc` | `60.0473 ms` |
| `phase_dt` | `+47.29 µs` (`+0.85°`) |
| `vsync_rms` | `1.81084 V` |
| `ngspice` exit code | `0` |
