# 131 — Ultrasonic Piezo Mist Humidifier Resonant Driver & Dry-Tank Auto-Shutoff

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** driving a 50 kHz resonant LC/class-E ultrasonic piezo transducer from a 12 V supply, with automatic dry-tank shutoff and fault latching.

## Circuit Summary
- **Supply & Resonant Stage:** `12 V` DC -> `L_res = 100 µH` -> low-side MOSFET (`S_mos`, `ron=0.08 Ω`) driven by `PB1` (`OC1A` / `do9`, 50 kHz Fast PWM)
- **Transducer Load:** Series `C_piezo = 100 nF` (`f0 ≈ 50.3 kHz`) + `R_water = 25 Ω` (`v_xdcr`)
- **Water-Level Sensor:** `V_water` PWL `4.0 V` full (`0..8 ms`), dropping to `0.5 V` dry (`8..14 ms`) into `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`)
- **Status Outputs:** `MIST_ON` (`PB0` / `do8`), `DRY_FAULT` (`PB2` / `do10`)

## Firmware Control
- 50 kHz Fast PWM (`ICR1 = 319`, `OCR1A = 160`) enabled when tank is full
- Hysteretic dry-tank detection (`DRY < 1.5 V` / `307` counts; `FULL >= 2.5 V` / `512` counts)
- Immediately shuts down PWM, clears `MIST_ON`, and asserts `DRY_FAULT` when tank runs dry

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 1u 14m 0 2u uic)
```

## Verified Results
| Phase | Window | `v(v_xdcr)` RMS | `MIST_ON` (`PB0`) | `DRY_FAULT` (`PB2`) |
| :--- | :--- | :---: | :---: | :---: |
| Full Tank | 3 ms – 7.5 ms | **8.9493 V** | **5.0000 V** | **0.0000 V** |
| Dry Tank | 10 ms – 13.5 ms | **0.0000 V** (`6.22e-15 V`) | **0.0000 V** | **5.0000 V** |

- `firmware.hex`: **897 bytes**
