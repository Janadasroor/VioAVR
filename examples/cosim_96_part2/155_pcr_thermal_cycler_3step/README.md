# 155 — DNA PCR 3-Stage Thermal Cycler (Denature → Anneal → Extend)

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** executing a 3-stage DNA PCR thermal profile (`95 °C → 55 °C → 72 °C`) on a fast-scaled thermal block using a bidirectional Peltier TEC H-bridge and fixed-point PI control.

## Circuit Summary
- **Thermal Block:** `C_blk = 1 µF`, `R_amb = 2 kΩ` to `V_amb = 1.0 V` (`25 °C` at `0.04 V/°C`, `τ = 2.0 ms`)
- **Bidirectional TEC H-Bridge:** `B_tec` current pump `1.2e-3 · (V(heat_an) - V(cool_an))` driven by dual-channel 50 kHz Timer1 PWM (`PB1` / `OC1A` / `do9` = `HEAT`, `PB2` / `OC1B` / `do10` = `COOL`)
- **Temperature Sensor:** `v_temp` (`0.04 V/°C`) -> `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`)

## Firmware Control
- Exact `8.0 ms` stage timing using `TOV1` overflow counting (`400` × `20 µs` frames per stage) with `1 MHz` ADC clock (`ADPS2`) so each control cycle completes within one PWM frame
- Bidirectional Q8 fixed-point PI controller (`KP = 280`, `KI = 8`, anti-windup clamped)

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 5u 24m 0 10u uic)
```

## Verified Results
| PCR Stage | Window | Target | Measured `v_temp` | Equivalent Temp |
| :--- | :--- | :---: | :---: | :---: |
| Denature | 5 ms – 7.8 ms | `3.80 V` (`95 °C`) | **3.8019 V** | **95.05 °C** |
| Anneal | 13 ms – 15.8 ms | `2.20 V` (`55 °C`) | **2.2088 V** | **55.22 °C** |
| Extend | 21 ms – 23.8 ms | `2.88 V` (`72 °C`) | **2.8951 V** | **72.38 °C** |

- `firmware.hex`: **1654 bytes**
