# 179 — IEEE 802.3af PoE Powered-Device (PD) Detection, Classification & Hot-Swap Switch

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** managing IEEE 802.3af Power-over-Ethernet startup phases: 25 kΩ detection (`8 V`), classification current sink (`18 V`), and UVLO-gated hot-swap pass MOSFET turn-on (`48 V`).

## Circuit Summary
- **PSE Supply (`V_poe`):** PWL `8 V` detection (`0..4 ms`) → `18 V` classification (`4..8 ms`) → `48 V` full power (`8..14 ms`)
- **Signature & Classification:** `R_sig = 25 kΩ` always connected; `SW_CLASS` (`PB0` / `do8`) switches in `R_class = 1 kΩ` only during `14..21 V`
- **Hot-Swap Pass Switch:** `SW_LOAD` (`PB1` / `do9`, `ron = 0.1 Ω`) connects `R_load = 100 Ω` only when `V_poe > 37 V` (with `34 V` UVLO hysteresis)
- **Status Output:** `POE_PG` (`PB2` / `do10`) asserted high during full-power operation
- **Voltage Sensing:** `110 kΩ / 10 kΩ` divider (`V_poe / 12`) into `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`)

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 5u 14m 0 10u uic)
```

## Verified Results
| Phase | Window | `SW_CLASS` (`PB0`) | `V_load` | `POE_PG` (`PB2`) |
| :--- | :--- | :---: | :---: | :---: |
| Detection (`8 V`) | 1 ms – 3.5 ms | **0.0000 V** | **80 µV** | **0.0000 V** |
| Classification (`18 V`) | 5 ms – 7.5 ms | **5.0000 V** | **180 µV** | **0.0000 V** |
| Full Power (`48 V`) | 10 ms – 13.5 ms | **0.0000 V** | **47.9520 V** | **5.0000 V** |

- `t_poe_pg` (`v(poe_pg) = 2.5 V`): **8.0000 ms**
- `firmware.hex`: **660 bytes**
