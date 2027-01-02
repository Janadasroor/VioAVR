# 163 — Industrial Vibratory Parts Feeder Bowl (100 Hz Amplitude Regulator)

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** regulating the vibration amplitude of a 100 Hz resonant electromagnet feeder bowl using half-wave PWM duty modulation and conditional anti-windup PI control, subjected to a heavier parts load step at `t = 15 ms`.

## Circuit Summary
- **Feeder Coil:** `24 V` DC supply, `L_coil = 5 mH`, `R_coil = 8 Ω`, freewheeling diode (`D_fw`), low-side MOSFET (`S_mos`, `ron=0.05 Ω`) driven by `PB1` (`OC1A` / `do9`, 100 Hz Timer1 PWM)
- **2nd-Order Bowl Envelope (`v_amp`):**
  - Stage 1: `B_exc` (`3.0e-3 · I(L_coil)`) -> `1 kΩ || 0.8 µF`
  - Stage 2: `B_bowl` (`1.0e-3 · V(v_exc)`) -> `2.2 kΩ || 2.2 µF`
  - Parts load step at `t = 15 ms`: `S_load` switches in `4.7 kΩ` extra damping across `v_amp`
- **Accelerometer Sensor:** `v_amp` -> `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`)

## Firmware Control
- Timer1 Mode 14 Fast PWM (`ICR1 = 19999`, prescaler 8 -> exact `100 Hz`, max duty `12000` / 60%)
- Q8 fixed-point PI controller (`KP = 3200`, `KI = 24`) regulating around `2.50 V` (`512` counts) with conditional anti-windup (`|err| < 180`)

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 5u 35m 0 10u uic)
```

## Verified Results
| Metric | Window | Value |
| :--- | :--- | :---: |
| `vamp_pre` (before load step) | 8 ms – 14.5 ms | **2.5932 V** |
| `vamp_post` (after load step) | 25 ms – 34.5 ms | **1.9845 V** |
| `icoil_rms` (overall) | 8 ms – 34.5 ms | **1.4827 A** |
| `icoil_pre` | 8 ms – 14.5 ms | **2.1160 A** |
| `icoil_post` | 25 ms – 34.5 ms | **1.7094 A** |

- `firmware.hex`: **1470 bytes**
