# Example 135: PIR Motion-Activated Soft-Fade LED Floodlight

Motion-activated 12V LED floodlight controller with ambient dusk interlock and soft-fade PWM ramping, co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **Sensors**:
  - `ADC0` (`PC0`, `channel=16`): Pyroelectric PIR bandpass output (`v_pir` centered at `2.5 V`, bipolar `1.0..4.0 V` motion swing at `t = 4..7 ms`; trigger `|v_pir - 2.5 V| > 0.8 V`).
  - `ADC1` (`PC1`, `channel=17`): LDR ambient dusk sensor (`v_dark = 4.0 V` = night; interlock threshold `> ~2.93 V`).
- **LED Floodlight Power Stage**:
  - `12 V` DC supply → `4x` series LEDs + `10 Ω` current-limiting resistor → low-side MOSFET `SW_LED` driven by `PB1` (`OC1A / do9`, Timer1 Mode 14 `62.5 kHz` Fast PWM).
  - `PB0` (`do8`): `ACTIVE` indicator high while the light is illuminated.
- **State Machine**: `ST_IDLE` → `ST_RAMP_UP` (`+4`/loop, ~3.3 ms) → `ST_HOLD` (`115` loops, ~6.0 ms) → `ST_RAMP_DOWN` (`-5`/loop, ~2.6 ms) → `ST_IDLE`.

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics

| Interval | State | LED Current AVG | `ACTIVE` (PB0) AVG |
| --- | --- | --- | --- |
| `0..3.5m` | Pre-motion (idle) | **0.78 µA** | 0.00 V |
| `8m..12m` | Full-on hold (100% PWM) | **344.5 mA** | **5.00 V** |
| `17m..20m` | Post fade-out | **0.30 mA** | 0.39 V |
