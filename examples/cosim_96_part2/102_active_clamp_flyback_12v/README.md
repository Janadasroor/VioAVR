# Example 102: Active-Clamp Flyback Converter (24V to 12V)

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of an isolated **Active-Clamp Flyback (ACF)** DC-DC converter regulating **24 V DC -> 12.0 V DC @ 0.5 A** (`24 ohm` load).

## Topology & Key Components

- **Primary Supply**: `V_in = 24.0 V`
- **Flyback Transformer** (opposite dot polarity):
  - `Lp = 100 uH` (`R_lp = 0.1 ohm`)
  - `Ls = 100 uH` (`R_ls = 0.05 ohm`)
  - Coupling coefficient `K = 0.985` (`Llk ≈ 2.98 uH`)
- **Primary Main Switch (`SW_MAIN`)**: Low-side MOSFET model driven by **PB1 (`OC1A` / `do9`)** with body diode and `C_ds = 150 pF`.
- **Active-Clamp Branch**: High-side `C_clamp = 1 uF` (`R_clamp_esr = 0.05 ohm`, `IC=12`) in series with complementary MOSFET `SW_CLAMP` driven by **PB2 (`OC1B` / `do10`, inverted with dead-time)** to recycle transformer leakage energy back into the clamp capacitor and limit peak drain voltage.
- **Secondary Output Stage**: Schottky rectifier `D_sec` -> `C_out = 100 uF` (`R_esr = 0.05 ohm`) -> `R_load = 24 ohm` (`0.5 A` @ `12 V`).
- **Feedback Divider**: `30k / 10k` (`Vout / 4`: `12.0 V -> 3.0 V`) feeding `ADC0` (`PC0`, `channel=16`, `chip=0`) via `avr_adc_bridge`.

## Firmware (`firmware.c`)

- **Timer1 Phase-Correct PWM (Mode 10, `ICR1 = 160`)**: `50.0 kHz` switching frequency
  - `OC1A` (PB1): Non-inverting main switch PWM (`OCR1A`)
  - `OC1B` (PB2): Inverting complementary clamp PWM (`OCR1B = OCR1A + 8`, **500 ns hardware dead-time per edge**)
- **Control Loop**: Fixed-point PI regulator (`Kp = 1/64`, `Ki = 1/256` per ADC sample) with soft-start reference ramp (`0 -> 614`) and anti-windup clamping (`MIN_DUTY = 4`, `MAX_DUTY = 80`).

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

## Verified Simulation Metrics (`.tran 2u 10m 0 4u uic`, window `6m..10m`)

| Metric | Value |
| --- | --- |
| `vout_avg` | `11.927 V` |
| `vout_min` / `vout_max` | `10.638 V` / `14.323 V` |
| `vout_ripple` | `3.685 V` |
| `v_clamp_avg` | `10.281 V` |
| `v_drain_pk` | `42.408 V` |
| `vfb_avg` | `2.982 V` |
| `firmware.hex` size | `1392 bytes` |
| Exit status | `0` (`126,937` data rows) |
