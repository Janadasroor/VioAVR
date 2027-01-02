# 109 — Shunt Active Power Filter (3rd-Harmonic Current Canceller)

Real-world VioAVR + VioMATRIXC co-simulation of a **shunt active power filter (APF)** using an **ATmega328P @ 16 MHz** to cancel 3rd-harmonic distortion from a non-linear 50 Hz AC load.

## Topology & Control

- **AC Source**: `10 Vpk @ 50 Hz` (`V_ac`), line impedance `R_line = 0.5 Ω`
- **Non-Linear Load**: `1.0 A @ 50 Hz` fundamental + `-0.4 A @ 150 Hz` 3rd harmonic (`1.40 A` peak, `0.7616 A` RMS uncompensated)
- **Current Sense**: `V_sense` 0 V sense source → `B_csense` (`2.5 V` midpoint, `1.0 V/A`) → `ADC0` (`PC0`, `channel=16`, `chip=0`) via `avr_adc_bridge.cm`
- **Extraction**: Timer0 CTC at `2 kHz` (`40` samples per 50 Hz cycle) runs a fixed-point `k = 3` (150 Hz) **sliding DFT** with `+2`-sample phase-lead compensation for ADC hold and ZOH delay
- **Actuation**: After one full cycle (`t ≥ 20 ms`), `PB0` (`APF_EN` / `do8`) goes HIGH and Timer1 `OC1A` (`PB1` / `do9`, `62.5 kHz` Fast PWM) drives a critically damped LC filter (`2 mH`, `47 Ω`, `4.7 µF`) feeding the shunt current injector `B_inj`

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 10u 60m 0 20u uic`)

| Metric | Uncompensated (`5m..20m`) | Compensated (`35m..55m`) | Change |
|---|---:|---:|---:|
| `i(V_ac)` RMS | `0.761577 A` | `0.731185 A` | `-0.030392 A` |
| `i(V_ac)` Peak | `1.40000 A` | `1.26995 A` | `-0.130047 A` |
| `v(pwm_f)` Avg | `2.51430 V` | `2.43753 V` | centered near `2.5 V` |

`firmware.hex`: `2758` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
