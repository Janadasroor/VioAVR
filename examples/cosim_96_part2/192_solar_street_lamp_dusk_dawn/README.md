# Example 192: Autonomous Solar Street Lamp (Dusk-to-Dawn + Two-Stage Dimming CC LED Driver)

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **Buck Constant-Current LED Power Stage**: `12 V` solar battery -> high-side switch (`PB1`/`OC1A`/`do9`, Timer1 Mode 10 @ `62.500 kHz`, `TOP = 128`) -> Schottky diode (`D_fw`) -> `L = 100 uH`, `C = 47 uF` -> 2× high-power white LEDs (`~3.0 V` each) + `R_shunt = 1.0 ohm` (`1.0 V/A`).
- **Sensors**:
  - `ADC0` (`channel=16`): LED current sense (`v(i_sns)` = `I_led` in Amps).
  - `ADC1` (`channel=17`): Photocell / LDR daylight voltage (`4.2 V` day `0–4 ms` -> `0.4 V` night `4–16 ms`, threshold `1.50 V` / `307` counts).
  - `PD2` (`di26`): Motion sensor (`HIGH` during `4–10 ms` -> `1.0 A` full-bright; `LOW` during `10–16 ms` -> `0.4 A` eco-dim).
- **Controller**: Q10 fixed-point PI current loop (`KP = 256`, `KI = 32`, `MAX_DUTY = 115/128`) with conditional-integration anti-windup and daylight shutdown.

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 2u 16m 0 4u uic`)

| Window | Mode | Target | Measured `I_led` |
| --- | --- | --- | --- |
| `1.0–3.5 ms` | Daylight (`4.2 V` LDR) | `0.00 A` | `0.000 A` (`2.87e-16 A`) |
| `6.0–9.5 ms` | Night + Motion (Full-Bright) | `1.00 A` | `1.002 A` |
| `12.0–15.5 ms` | Night Idle (Eco-Dim) | `0.40 A` | `0.394 A` |
