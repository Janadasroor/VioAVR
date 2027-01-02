# 107 — Solar-Battery-Grid Hybrid Power Arbiter (Seamless 12 V DC Bus)

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** seamlessly arbitrating three power sources onto a critical 12 V DC bus (`12 Ω` load, `470 µF` hold-up capacitor) using priority hysteresis (Solar -> Battery -> Grid) and make-before-break ideal-diode MOSFET switching.

## Circuit Summary
- **Sources:**
  - Solar (`V_pv`): PWL `14.0 V` (`0..6 ms`), drops to `6.0 V` cloud (`6..18 ms`) — `SW_PV` on `PB0` (`do8`)
  - Battery (`V_bat`): PWL `12.6 V` (`0..12 ms`), drops to `10.5 V` low-SoC (`12..18 ms`) — `SW_BAT` on `PB1` (`do9`)
  - Grid Adapter (`V_grid`): DC `12.0 V` — `SW_GRID` on `PB2` (`do10`)
- **Switches:** Voltage-controlled MOSFETs (`ron=0.05 Ω`, `roff=1 MΩ`) in series with ideal diodes (`is=1e-2 n=0.3 rs=0.01`)
- **Load:** `R_load = 12 Ω` (~1 A @ 12 V), `C_bus = 470 µF`
- **Sensing:** Three 30 kΩ / 10 kΩ dividers (`V / 4`): `ADC0` (`Vpv`, `channel=16`), `ADC1` (`Vbat`, `channel=17`), `ADC2` (`Vbus`, `channel=18`)

## Firmware Control
- Priority: **Solar -> Battery -> Grid**
- Hysteretic validity thresholds:
  - Solar: ON `>= 12.0 V` (`614`), OFF `< 11.5 V` (`588`)
  - Battery: ON `>= 11.8 V` (`604`), OFF `< 11.2 V` (`573`)
- Make-before-break switch handoff on `PORTB` ensures zero bus collapse during failover.

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 5u 18m 0 10u uic)
```

## Verified Results
| Phase | Window | Active Switch | `Vbus` Avg | `Vbus` Min |
| :--- | :--- | :--- | :---: | :---: |
| Solar | 2 ms – 5 ms | `SW_PV` (`PB0` = 5 V) | **13.8936 V** | **13.8936 V** |
| Battery | 8 ms – 11 ms | `SW_BAT` (`PB1` = 5 V) | **12.5013 V** | **12.5013 V** |
| Grid | 14 ms – 17 ms | `SW_GRID` (`PB2` = 5 V) | **11.9047 V** | **11.9047 V** |

- Overall minimum `Vbus` (`2 ms – 17 ms`, including transitions): **11.9047 V**
- `firmware.hex`: **1126 bytes**
