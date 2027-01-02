# Example 185: Qi Wireless Power Receiver (100 kHz Coupled Coil + 5.0V Buck)

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of a **Qi wireless power receiver** with a `100 kHz` inductively coupled resonant coil link, Schottky bridge rectifier, and closed-loop `5.0 V` buck post-regulator.

## Architecture

- **TX Resonant Link:** `100 kHz`, `12 Vpk` sine drive (`R_tx = 4.2 Ω`, `C_tx = 105 nF`, `L_tx = 24 µH`).
- **RX Resonant Link & Rectifier:** Coupled coil (`L_rx = 10 µH`, `R_rx = 0.8 Ω`, `C_rx = 250 nF`, `K = 0.6`) feeding a Schottky full-bridge rectifier (`C_rect = 47 µF`, `V_rect ≈ 9.3 V`).
- **Buck Post-Regulator:** `SW` on `PB1` (`OC1A`/`do9`, Timer1 Fast PWM Mode 14, `ICR1 = 255` -> `62.5 kHz`), freewheeling Schottky diode, `L = 100 µH`, `Cout = 100 µF`, `R_load = 10 Ω` (`500 mA` @ `5.0 V`).
- **Feedback:** `Vout / 2` (`10 kΩ` / `10 kΩ` divider) into `ADC0` (`PC0`, `channel=16`, `ADC_TARGET = 512`).
- **Status:** `PB0` (`do8`, `QI_CHG_OK`) asserts HIGH once `Vout` stays within `4.75 V – 5.25 V` for `8` consecutive samples.

## Firmware (`firmware.c`)

- Fixed-point Q10 PI controller (`KP_Q10 = 100`, `KI_Q10 = 24`) with conditional anti-windup regulates `Vout` to `5.0 V`.

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results (`6.0 ms – 10.0 ms`)

| Metric | Value |
|---|---|
| `vrect_avg` | `9.34466 V` |
| `vout_avg` | `5.04651 V` |
| `vout_min` / `vout_max` | `4.77782 V` / `5.41944 V` |
| `vout_pp` | `0.641621 V` |
| `qi_chg_ok` | `3.40009 V` |
| `ngspice` exit code | `0` (`1077758` rows) |
