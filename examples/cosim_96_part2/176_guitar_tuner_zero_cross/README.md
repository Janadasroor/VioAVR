# Example 176: Chromatic Guitar Tuner (Zero-Crossing Pitch Detector)

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **Pickup Input (`v_pickup`)**: `2.5 V`-biased `±1.5 Vpk` sine stepping through three pitches targeting **A4 = 440 Hz**:
  - `0–10 ms`: **380 Hz** (Flat, `T = 2.632 ms` = `5263` ticks)
  - `10–20 ms`: **440 Hz** (In-Tune A4, `T = 2.273 ms` = `4545` ticks)
  - `20–30 ms`: **510 Hz** (Sharp, `T = 1.961 ms` = `3922` ticks)
- **Schmitt Trigger Comparator**: `adc_bridge(in_low=2.3 in_high=2.7)` converts the pickup waveform into clean logic edges on `PD2` (`di26`).
- **Period Measurement**: Timer1 runs free at `2.0 MHz` (`prescaler = 8`, `0.5 us/tick`). Rising-edge period classification drives:
  - `LED_FLAT` (`PB0`/`do8`): `period > 4800` ticks (`< 417 Hz`)
  - `LED_TUNE` (`PB1`/`do9`): `4250 <= period <= 4800` ticks (`417–471 Hz`)
  - `LED_SHARP` (`PB2`/`do10`): `period < 4250` ticks (`> 471 Hz`)

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 5u 30m 0 10u uic`)

| Window | Pitch | `LED_FLAT` | `LED_TUNE` | `LED_SHARP` |
| --- | --- | --- | --- | --- |
| `5.0–9.5 ms` | `380 Hz` (Flat) | `5.00 V` | `0.00 V` | `0.00 V` |
| `15.0–19.5 ms` | `440 Hz` (In-Tune) | `0.00 V` | `5.00 V` | `0.00 V` |
| `25.0–29.5 ms` | `510 Hz` (Sharp) | `0.00 V` | `0.00 V` | `5.00 V` |
