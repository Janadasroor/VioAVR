# 115 — Digital Capacitance Meter (RC Time-Constant Timer & Readout)

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** measuring an unknown capacitor (`C_DUT = 2.2 µF`) via its RC charging time constant through a precision resistor (`R_ref = 1 kΩ`, theoretical `τ = R·C = 2.20 ms`).

## Circuit Summary
- **Charge Drive:** `PB0` (`do8`, `CHG_DRV`) -> `R_ref = 1 kΩ` -> `vcap`
- **Test Capacitor:** `C_DUT = 2.2 µF` (`vcap` to `0`)
- **Discharge Switch:** `PB2` (`do10`, `DIS_SW`) -> `S_dis` (`ron = 10 Ω`, `roff = 10 MΩ`)
- **ADC Sensing:** `vcap` -> `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`)
- **PWM Readout:** `PB1` (`do9`, `OC1A`) -> 50 kHz PWM -> RC low-pass filter (`1 kΩ`, `1 µF`) -> `cap_out`
- **Status Flag:** `PB3` (`do11`, `MEAS_DONE`) asserted high upon completion

## Firmware Sequence
1. Discharge `C_DUT` via `DIS_SW` until `ADC0 < 20` (`< 0.10 V`).
2. Release `DIS_SW`, reset Timer1 (prescaler 8, `0.5 µs/tick`), drive `CHG_DRV` high.
3. Poll `ADC0` until `vcap >= 3.16 V` (`63.2%` of 5.0 V, `ADC >= 647`).
4. Stop Timer1, capture `TCNT1`, convert to proportional 50 kHz PWM duty on `PB1`, and assert `MEAS_DONE` high.

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 5u 15m 0 10u uic)
```

## Verified Results
- `t_vcap_tau` (`v(vcap) = 3.16 V`): **2.2554 ms** (theoretical `τ = 2.200 ms`)
- `t_meas_done` (`v(meas_done) = 2.5 V`): **2.3141 ms**
- `cap_out_avg` (`10 ms – 15 ms`): **0.9046 V** (`min = 0.8930 V`, `max = 0.9197 V`)
- `firmware.hex`: **1265 bytes**
