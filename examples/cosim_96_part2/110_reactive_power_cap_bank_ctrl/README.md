# Example 110: Automatic Power-Factor Correction (APFC) 3-Step Capacitor Bank Controller

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of an **Automatic Power-Factor Correction (APFC)** controller driving a 3-step binary-weighted AC capacitor bank across a lagging inductive motor load.

## Topology & Key Components

- **50 Hz AC Supply**: `V_ac = 24.0 Vpk` (`16.97 Vrms`) with `R_sense = 0.2 ohm` current shunt.
- **Inductive Motor Load**: `R_motor = 10 ohm`, `L_motor = 40 mH` (`X_L = 12.57 ohm` @ 50 Hz, uncompensated `PF ≈ 0.62` lagging).
- **Binary-Weighted PFC Capacitor Bank** (bidirectional AC switches `SW_AC`, `1 ohm` series ESR/inrush damping):
  - Stage bit 0 (`PB0` / `do8`): `C1 = 100 uF`
  - Stage bit 1 (`PB1` / `do9`): `C2 = 200 uF`
  - Stage bit 2 (`PB2` / `do10`): `C3 = 400 uF`
- **Zero-Crossing Comparators**: Smooth `tanh` comparators feeding `adc_bridge`:
  - `V_ZC` -> `PD2` (`di26`)
  - `I_ZC` -> `PD3` (`di27`)
- **Auxiliary Line Monitor**: Scaled AC sense feeding `ADC0` (`PC0`, `channel=16`, `chip=0`) via `avr_adc_bridge`.

## Firmware (`firmware.c`)

- Configures **Timer1** in normal mode with prescaler `8` (`2 MHz`, `0.5 us/tick`).
- Holds stage `0` for the first full AC cycle so the uncompensated baseline (`5m..25m`) is captured cleanly.
- Measures the lagging phase delay from `V_ZC` rising edge to `I_ZC` rising edge each cycle.
- Steps the 3-bit binary capacitor bank upward whenever `lag > 0.80 ms` (`14.4°`, `PF < 0.968`), locking at **Stage 2 (`C2 = 200 uF`)** where `PF > 0.95`.

## Build & Verify

```bash
make all
make sim
```

Or directly:

```bash
/usr/bin/avr-gcc -mmcu=atmega328p -O2 -Wall -Wextra -o firmware.elf firmware.c
/usr/bin/avr-objcopy -O ihex -R .eeprom firmware.elf firmware.hex
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Simulation Metrics (`.tran 20u 100m 0 40u uic`)

| Metric | Value |
| --- | --- |
| `i_uncomp_rms` (`5m..25m`) | `1.108 A` |
| `pf_uncomp` (`5m..25m`) | `0.627` |
| `i_comp_rms` (`70m..100m`) | `0.761 A` (`-31.3%`) |
| `pf_comp` (`70m..100m`) | `0.953` |
| Active bank (`70m..100m`) | `C1=0.0 V`, `C2=5.0 V`, `C3=0.0 V` (stage `010`) |
| `firmware.hex` size | `811 bytes` |
| Exit status | `0` (`2,577` data rows) |
