# 108: Automatic Transfer Switch (ATS) Break-Before-Make Controller

VioAVR + VioMATRIXC co-simulation of an ATmega328P-based Mains-to-Generator Automatic Transfer Switch feeding a `10 ohm` load.

## Architecture
- **MCU**: ATmega328P @ 16 MHz (`firmware.c` -> `firmware.hex`)
- **Sources**: Mains AC (`12 Vrms`, 50 Hz, fails to `0 V` at `t = 20 ms`) and Backup Generator AC (`12 Vrms`, 50 Hz).
- **Sensing**: Precision full-wave rectifiers (`0.25x` scaling) + RC envelope detectors feeding `ADC0` (`channel=16`, Mains) and `ADC1` (`channel=17`, Generator).
- **Contactors**: `SW_MAINS` (`PB0` / `do8`), `SW_GEN` (`PB1` / `do9`), and `ON_GEN` status indicator (`PB2` / `do10`).
- **Protection**: Opens `SW_MAINS` on brownout (`ADC0 < 450`), enforces a `3.0 ms` break-before-make dead-time (`>= 2 ms`), confirms generator ready (`ADC1 >= 500`), closes `SW_GEN`, and asserts `ON_GEN`.

## Build & Run
```bash
make        # compiles firmware.elf and firmware.hex
make sim    # runs ngspice batch co-simulation (circuit.cir)
```
