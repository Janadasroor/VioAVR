# Example 150: TPMS MEMS Wheatstone Bridge & Rapid-Leak Warning

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of a **Tire Pressure Monitoring System (TPMS)** using a 4-element piezoresistive MEMS Wheatstone bridge, instrumentation amplifier, dual-criteria fault detection (`dP/dt` rapid leak + absolute low pressure), and a `10 kHz` RF alert burst.

## Topology & Key Components

- **Pressure Profile (`P_psi`)**: `35 PSI` normal (`0..6 ms`) -> puncture leak ramp down to `18 PSI` (`6..14 ms`, `-2.125 PSI/ms`).
- **MEMS Wheatstone Bridge**: `5.0 V` excitation, 4 active piezoresistors (`R0 = 1000 ohm`, `±1 ohm/PSI`).
- **Instrumentation Amplifier**: Gain `G = 20` -> exact **`0.10 V / PSI`** (`3.50 V` normal, `1.80 V` punctured), filtered by `1k / 10 nF` -> `v_psi` -> `avr_adc_bridge(channel=16 chip=0)` -> `PC0` / `ADC0`.
- **Alert Outputs**:
  - **PB0 (`do8`)**: `LOW_PSI_WARN` (asserted when `v_psi < 2.60 V` / `26 PSI`).
  - **PB1 (`do9`)**: `RAPID_LEAK` (asserted when drop rate exceeds `~1.0 PSI/ms`).
  - **PB2 (`OC1B` / `do10`)**: `10.0 kHz` RF alert burst (Timer1 CTC hardware toggle, `OCR1A = 799`).

## Firmware (`firmware.c`)

- Samples `ADC0` (prescaler `64`) every `~1 ms` (`950 us` delay + conversion).
- Computes `drop = prev_adc - cur_adc` to trigger `RAPID_LEAK` (`drop > 20` counts) well before pressure reaches the static floor.
- Checks `cur_adc < 532` (`< 2.60 V`) for `LOW_PSI_WARN`.
- Enables the `10.0 kHz` RF alert burst on `PB2` when either fault latches.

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

## Verified Simulation Metrics (`.tran 5u 16m 0 10u uic`)

| Metric | Value |
| --- | --- |
| `vpsi_normal` (`1m..5.5m`) | `3.500 V` (`35 PSI`) |
| `vpsi_puncture` (`14.2m..16m`) | `1.800 V` (`18 PSI`) |
| `rapid_leak_t` | `7.135 ms` |
| `low_psi_t` | `11.152 ms` |
| `rf_rms` (`12m..16m`) | `3.531 V` (`10.0 kHz` burst) |
| `firmware.hex` size | `946 bytes` |
| Exit status | `0` (`3,840` data rows) |
