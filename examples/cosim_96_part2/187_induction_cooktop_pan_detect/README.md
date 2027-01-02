# 187 — Induction Cooktop Quasi-Resonant Coil Driver & Ferromagnetic Pan-Presence Detector

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** driving a 30 kHz quasi-resonant induction cooktop work coil (`100 µH`, `220 nF`) and shutting down heating immediately when the ferromagnetic pan is lifted and high-Q ringing develops.

## Circuit Summary
- **DC Bus & Resonant Tank:** `24 V` DC supply, `L_coil = 100 µH`, `C_res = 220 nF` (`f0 ≈ 33.9 kHz`), parasitic `R_nopan = 500 Ω`
- **Pan Damping Load:** `R_pan = 15 Ω` switched in during `0..7 ms` (pan present), opened during `7..14 ms` (pan lifted → high-Q ringing)
- **Drive Switch:** Low-side MOSFET (`S_mos`, `ron=0.1 Ω`) driven by `PB1` (`OC1A` / `do9`, 30 kHz Fast PWM, `ICR1 = 532`, `OCR1A = 200`)
- **Peak Envelope Detector:** `D_env` + `C_env = 100 nF` + `19 kΩ / 1 kΩ` divider (`V_ring / 20`) into `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`)
- **Fault Output:** `NO_PAN_ERR` (`PB0` / `do8`)

## Firmware Control
- 30 kHz heating PWM active while pan damping keeps `V_env < 3.0 V` (`614` counts)
- After 3 consecutive samples `>= 614`, immediately disables heating PWM and latches `NO_PAN_ERR` high

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 1u 14m 0 2u uic)
```

## Verified Results
| Phase | Window | `v_env` | PWM (`gate_an`) Avg | `NO_PAN_ERR` (`PB0`) |
| :--- | :--- | :---: | :---: | :---: |
| Pan Present | 2 ms – 6.5 ms | **2.7579 V** avg (**2.8092 V** max) | **1.8903 V** (~37.8% duty) | **0.0000 V** |
| Pan Lifted Peak | 7.5 ms – 9 ms | **3.1797 V** max | — | — |
| Fault Shutdown | 10 ms – 13.5 ms | — | **0.0000 V** (OFF) | **5.0000 V** |

- `t_err_trip` (`v(no_pan_err) = 2.5 V`): **7.0960 ms** (96 µs after pan lift at 7.0 ms)
- `firmware.hex`: **721 bytes**
