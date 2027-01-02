# 171 — Auto-Wah Guitar Effect Pedal (Swept Resonant Bandpass Filter)

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** implementing an expression-pedal-controlled auto-wah effect with dual selectable resonant RLC bandpass filters (`400 Hz` Low-Wah / `1.2 kHz` High-Wah) and a PWM sweep CV output.

## Circuit Summary
- **Guitar Chord Input:** `400 Hz` (`1.0 Vpk`) + `1.2 kHz` (`1.0 Vpk`) series sine sources (`v_gtr`)
- **Dual Resonant RLC Bandpass Filters:**
  - Low-Wah (`~400.4 Hz`, `Q ≈ 2.51`): `L_lo = 10 mH`, `C_lo = 15.8 µF`, `R_lo = 10 Ω`, switched by `SW_LOW` (`PB0` / `do8`)
  - High-Wah (`~1199.7 Hz`, `Q ≈ 3.02`): `L_hi = 10 mH`, `C_hi = 1.76 µF`, `R_hi = 25 Ω`, switched by `SW_HI` (`PB1` / `do9`)
- **Expression Pedal:** `V_pedal` PWL heel-down `0.5 V` (`0..8 ms`) → toe-down `4.5 V` (`8..16 ms`) into `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`)
- **PWM Sweep CV:** `PB2` (`do10` / `OC1B`) -> RC low-pass filter (`1 kΩ`, `1 µF`) -> `cv_out`

## Firmware Control
- Timer1 Mode 14 Fast PWM (`ICR1 = 319`, 50 kHz) on `OC1B` (`PB2`) tracking `ADC0`
- Hysteretic bandpass selector: switches to High-Wah above `~2.69 V` (`550` counts) and back to Low-Wah below `~2.29 V` (`470` counts)

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 5u 16m 0 10u uic)
```

## Verified Results
| Position | Window | `v_wah` RMS | `cv_out` Avg | `SW_LOW` (`PB0`) | `SW_HI` (`PB1`) |
| :--- | :--- | :---: | :---: | :---: | :---: |
| Heel-Down | 2 ms – 7.5 ms | **0.6210 V** | **0.0000 V** | **5.0000 V** | **0.0000 V** |
| Toe-Down | 10 ms – 15.5 ms | **0.7151 V** | **4.8755 V** | **0.0000 V** | **5.0000 V** |

- `firmware.hex`: **983 bytes**
