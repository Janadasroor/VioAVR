# 123 — Electromagnetic Levitation (MagLev) Steel-Ball Suspension PID Controller

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** stabilizing an open-loop unstable electromagnetic levitation plant at `z_ref = 2.50 V` using a fixed-point PID lead-lag loop and 62.5 kHz PWM coil drive.

## Circuit Summary
- **Electromagnet Coil:** `12 V` supply, `L_coil = 2 mH` (`ic=1.5 A`), `R_coil = 4 Ω`, freewheeling diode (`D_fw`), low-side MOSFET switch (`S_mos`, `ron=0.05 Ω`) driven by `PB1` (`OC1A` / `do9`, 62.5 kHz Fast PWM)
- **Linearized Unstable MagLev Plant:**
  - `dv_z/dt = 1000·(1.5 - I_coil) + 150·(z_pos - 2.5) - 500·v_z`
  - `dz_pos/dt = 1000·v_z` (initial condition `z_pos = 2.8 V`, mechanical stop diodes at `0 V` and `5 V`)
- **Gap Sensor:** `z_pos` -> `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`)
- **Status Output:** `LEV_LOCK` on `PB0` (`do8`), asserted high after 12 consecutive samples within `±20` ADC counts (`±0.098 V`) of `2.50 V`

## Firmware Control
- Timer1 Mode 14 Fast PWM (`ICR1 = 255`, 62.5 kHz, equilibrium duty `128`)
- Q4 fixed-point PID gains: `KP = 64` (4.0/LSB), `KI = 1` (0.0625/LSB·step, integral clamped `±512`), `KD = 1600` (100.0/ΔLSB lead damping)

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 5u 25m 0 10u uic)
```

## Verified Results (15 ms – 25 ms Steady State)
- `z_avg`: **2.5022 V** (target `2.500 V`)
- `z_min` / `z_max`: **2.4295 V** / **2.5626 V**
- `z_ripple`: **0.1331 V** (133.1 mVpp)
- `i_coil_avg`: **1.5247 A**
- `LEV_LOCK` (`lock_avg`): **5.0000 V** (solid lock)
- `firmware.hex`: **1523 bytes**
