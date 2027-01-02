# 147 — Automotive Rain-Sensing Windshield Wiper & Auto-Park Controller

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** controlling a 12 V windshield wiper motor from an optical rain sensor, with automatic return-to-park limit-switch homing after rain stops.

## Circuit Summary
- **Wiper Motor:** `12 V` DC supply, `L_mot = 500 µH`, `R_mot = 3 Ω`, freewheeling diode (`D_fw`), low-side MOSFET (`S_mos`, `ron=0.05 Ω`) driven by `PB1` (`OC1A` / `do9`, 50 kHz Fast PWM)
- **Optical Rain Sensor:** `V_rain` PWL: dry `0.5 V` (`0..4 ms`), heavy rain `4.0 V` (`4..12 ms`), dry `0.5 V` (`12..20 ms`) -> `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`)
- **Crank-Angle & Park Switch:** `B_ang` integrates `1.3e-4 · I(L_mot)` onto `1 µF` (`v_angle` `0..5 V` full cycle); `B_park` asserts `5 V` when `v_angle < 0.25 V` or `>= 5.0 V`, feeding `PD2` (`di26`) via `adc_bridge`

## Firmware State Machine
- `WIPER_PARKED`: motor off (`OCR1A = 0`) until `rain >= 2.5 V` (`512` counts)
- `WIPER_FAST`: 80% duty (`OCR1A = 256`) during heavy rain; transitions to `WIPER_PARKING` when `rain < 1.5 V` (`307` counts)
- `WIPER_PARKING`: 50% duty (`OCR1A = 160`) until `left_park && parked`, then stops motor cleanly at home

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 5u 20m 0 10u uic)
```

## Verified Results
| Phase | Window | Motor Current (`I(L_mot)`) |
| :--- | :--- | :---: |
| Dry (Initial) | 1 ms – 3.5 ms | **12.0 µA** (off) |
| Heavy Rain | 6 ms – 11.5 ms | **3.9344 A** (fast wipe) |
| Post-Park Stop | 17 ms – 20 ms | **12.0 µA** (stopped) |

- `t_park_trip` (`v(v_angle) = 5.0 V`): **15.8045 ms** (3.80 ms after rain stopped at 12.0 ms)
- `park_final` (`17 ms – 20 ms`): **5.0000 V**
- `firmware.hex`: **1044 bytes**
