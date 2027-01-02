# Example 104: Bidirectional DC Microgrid Half-Bridge Converter (24V Bus <-> 12V Battery Storage)

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **Power Stage**: Synchronous half-bridge (`SW_HS` on `PB1`/`do9`, `SW_LS` on `PB2`/`do10`, 40 kHz phase-correct PWM with 375 ns dead-time) coupling a 24 V DC microgrid bus (`C_bus = 220 uF`, `R_esr = 0.03 ohm`, `R_load = 48 ohm`) to a 12 V battery (`V_bat = 12 V`, `R_bat = 0.1 ohm`) through a `100 uH` inductor (`R_l1 = 0.05 ohm`).
- **Source Disconnect**: 24 V main source (`R_src = 0.5 ohm`) disconnects cleanly at `t = 5.0 ms` via a controlled switch (`S_src`).
- **Feedback**: `70k / 10k` resistor divider (`Vbus / 8`, `24.0 V -> 3.00 V -> 614 ADC counts`) fed into `ADC0` (`channel=16`) via `avr_adc_bridge.cm`.
- **Operating Modes** (`PB3`/`do11` indicates active mode: LOW = buck-charge, HIGH = backup boost):
  1. **Grid-Connected Buck-Charge (`0..5 ms`)**: Drives `SW_HS` at fixed charging duty (`107/200 = 53.5%`) to push energy from the 24 V bus into the 12 V battery (`I_bat > 0`).
  2. **Islanded Backup Boost (`>=5 ms`)**: Detects the bus voltage droop below `21.5 V` (`ADC < 550`) for two consecutive samples, reverses power flow (`I_bat < 0`), and engages a Q10 fixed-point PI voltage controller (`KP = 384`, `KI = 4`) with anti-windup to regulate the 24 V microgrid bus back to `24.0 V`.

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 2u 10m 0 4u uic`)

| Window | Metric | Value |
| --- | --- | --- |
| Charging (`2.0–4.5 ms`) | `vbus_chg_avg` | `22.81 V` (`22.61–23.03 V`) |
| Charging (`2.0–4.5 ms`) | `ibat_chg_avg` | `+3.33 A` |
| Disconnect (`5.0–7.0 ms`) | `vbus_drop_min` | `20.71 V` @ `5.30 ms` |
| Backup Boost (`7.0–9.8 ms`) | `vbus_bst_avg` | `24.06 V` |
| Backup Boost (`7.0–9.8 ms`) | `vbus_bst_ripple` | `2.17 V` (`23.16–25.33 V`) |
| Backup Boost (`7.0–9.8 ms`) | `ibat_bst_avg` | `-0.90 A` |
