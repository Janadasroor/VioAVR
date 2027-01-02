# Example 166: Closed-Loop Bipolar Stepper Motor Servo with Stall Detection

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of a **2-phase bipolar stepper motor** with analog rotor position encoder feedback, mechanical jam stall detection, and reduced-speed recovery.

## Topology & Key Components

- **2-Phase Bipolar Stepper Coils** (`±12 V` equivalent H-bridges, `L = 2 mH`, `R = 8 ohm` per phase):
  - Coil A: `A+` (**PB0 / `do8`**), `A-` (**PB1 / `do9`**)
  - Coil B: `B+` (**PB2 / `do10`**), `B-` (**PB3 / `do11`**)
- **Encoder & Mechanical Jam**:
  - Rotor position integrator (`C_enc = 1 uF`) integrates active phase current magnitude unless mechanically jammed during **`t = 8 ms .. 12 ms`**.
  - `v_enc` -> `avr_adc_bridge(channel=16 chip=0)` -> `PC0` / `ADC0`.
- **Fault Output**: `STALL_ALM` on **PB4 (`do12`)**.

## Firmware (`firmware.c`)

- Drives a 4-state full-step bipolar commutation table at `500 us/step` (`2000 steps/s`).
- Tracks commanded position vs `ADC0` encoder feedback.
- Asserts `STALL_ALM` (`PB4`) when following error exceeds `70` counts (`~0.34 V`), and slows the step interval to `1200 us/step` (`~833 steps/s`) for torque recovery.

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

## Verified Simulation Metrics (`.tran 5u 18m 0 10u uic`)

| Metric | Value |
| --- | --- |
| `ia_rms` / `ib_rms` | `1.226 A` / `1.235 A` |
| `enc_pre_jam` (`t = 8 ms`) | `1.319 V` |
| `enc_end_jam` (`t = 12 ms`) | `1.324 V` (stalled) |
| `enc_final` (`t = 18 ms`) | `2.564 V` (recovered) |
| `stall_alm_t` | `8.944 ms` |
| `firmware.hex` size | `979 bytes` |
| Exit status | `0` (`2,126` data rows) |
