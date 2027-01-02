# 133 — Smart Irrigation Solenoid Valve Controller (Peak-and-Hold)

Real-world VioAVR + VioMATRIXC co-simulation of a **smart irrigation solenoid valve controller** combining a closed-loop soil moisture plant with energy-saving **peak-and-hold PWM coil drive** on an **ATmega328P @ 16 MHz**.

## Topology & Control

- **Solenoid Load**: `12 V` DC supply (`V_sol`), `L_sol = 5 mH`, `R_sol = 12 Ω` (`τ = 0.417 ms`), freewheeling diode `D_fw`, low-side MOSFET `S_mos` driven by `PB1` (`OC1A` / `do9`, `10 kHz` Fast PWM)
- **Soil Moisture Plant**: RC integrator (`C_soil = 1 µF`, `IC = 0.8 V` dry) charged at `0.30 V/ms` whenever `I(L_sol) > 0.2 A`, feeding `ADC0` (`PC0`, `channel=16`, `chip=0`) via `avr_adc_bridge.cm`
- **Firmware State Machine**:
  - `IDLE → PULLIN`: when `v_soil < 1.5 V` (`307` counts), drives `100%` duty (`OCR1A = 1599`) for `2 ms` (timed by Timer0 CTC `1 ms` tick)
  - `PULLIN → HOLD`: after `2 ms`, drops to `40%` duty (`OCR1A = 640`) to hold the valve open at reduced power
  - `HOLD → IDLE`: when `v_soil ≥ 3.5 V` (`717` counts), sets `0%` duty to shut off the valve

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 5u 20m 0 10u uic`)

| Metric | Window | Value |
|---|---|---:|
| `i_pull_avg` | `0.5m..2m` | `0.891968 A` (`i_pull_max = 0.986641 A`) |
| `i_hold_avg` | `4m..8m` | `0.376711 A` |
| `i_off_avg` | `14m..19m` | `1.19993e-05 A` |
| `vsoil_final` | `14m..19m` | `3.59893 V` |

`firmware.hex`: `1175` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
