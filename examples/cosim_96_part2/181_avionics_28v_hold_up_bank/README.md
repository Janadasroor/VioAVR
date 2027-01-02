# 181 — MIL-STD-704 Avionics 28V Bus Hold-Up Capacitor Bank

Real-world VioAVR + VioMATRIXC co-simulation of a **MIL-STD-704 28 V avionics bus hold-up capacitor bank and ride-through controller** on an **ATmega328P @ 16 MHz**.

## Topology & Control

- **Main Aircraft Bus (`v_in`)**: `28 V` DC with a complete `4 ms` power interrupt (`0 V`) during `t = 6..10 ms`, feeding the `28 Ω` (`1.0 A`) avionics load (`C_load = 100 µF`) via ideal diode `D_in`
- **Hold-Up Bank (`C_hold`)**: `470 µF` capacitor bank precharged toward `40 V` during normal flight (`SW_CHG`, `PB1` / `do9`)
- **Discharge Regulator (`SW_DIS`)**: Current-limited hold-up regulator enabled by `PB0` (`do8`) during outage, holding `v_load` regulated above `22 V` while asserting `HOLDUP_ACT` (`PB2` / `do10`)
- **Sensing**: `ADC0` (`PC0`, `channel=16`, `chip=0`) reads `v_load / 10`; `ADC1` (`PC1`, `channel=17`, `chip=0`) reads `v_in / 10`
- **Firmware**: Triggers hold-up immediately when `v_in < 22 V` (`ADC < 450`) and restores normal flight precharge mode when `v_in ≥ 24 V` (`ADC ≥ 492`).

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 2u 14m 0 4u uic`)

| Metric | Window | Value |
|---|---|---:|
| `vhold_pre` | `4m..5.8m` | `39.9968 V` |
| `act_pre` | `4m..5.8m` | `0.00000 V` |
| `vload_min` | `6m..10m` | `26.7610 V` |
| `vload_avg` | `6m..10m` | `26.7754 V` |
| `vhold_end` | `6m..10m` | `32.0789 V` |
| `act_drop` | `6.2m..9.9m` | `5.00000 V` |

`firmware.hex`: `1053` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
