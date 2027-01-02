# Example 142: Power-Line Communication (PLC) 50 kHz Carrier Coupler

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of a **burst-modulated `50 kHz` PLC carrier** coupled over a `50 Hz` AC power line (`12 Vpk`, `50 ohm` impedance) with receiver high-pass rejection and envelope carrier detection.

## Topology & Key Components

- **50 Hz AC Mains**: `V_ac = 12.0 Vpk` @ `50 Hz` through `R_line = 50 ohm` line impedance (`plc_bus`).
- **TX Capacitive Coupler**: **PB1 (`OC1A` / `do9`)** Timer1 CTC `50.0 kHz` carrier (`OCR1A = 159`) -> `C_tx = 100 nF` -> `plc_bus`.
- **RX 2nd-Order High-Pass Filter**: Two buffered CR stages (`10 nF / 1k`, `fc ≈ 15.9 kHz`) rejecting `50 Hz` mains by `~100 dB` while passing `50 kHz` PLC bursts.
- **Envelope Detector**: Schottky diode `D_SCH` + `22 nF / 4.7k` (`tau ≈ 103 us`) -> `v_plc_rx` -> `avr_adc_bridge(channel=16 chip=0)` -> `PC0` / `ADC0`.
- **Carrier Detect Output**: `PLC_RX_VALID` on **PB0 (`do8`)**.

## Firmware (`firmware.c`)

- Runs a deterministic `~100 us`/tick loop (`ADC0` prescaler `64` + `48 us` delay).
- Enables the `50.0 kHz` Timer1 carrier burst from `t ≈ 5.0 ms` to `t ≈ 15.0 ms`.
- Continuously samples `v_plc_rx` and drives `PLC_RX_VALID` (`PB0`) HIGH when `ADC0 > 200` (`~0.98 V`).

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

## Verified Simulation Metrics (`.tran 2u 20m 0 4u uic`)

| Metric | Value |
| --- | --- |
| `rx_off_avg` (`1m..4.5m`) | `-11.9 uV` (`~0.000 V`) |
| `rx_on_avg` (`7m..14m`) | `3.406 V` |
| `rx_on_pk` (`5m..15m`) | `3.763 V` |
| `valid_off_avg` / `valid_on_avg` | `0.000 V` / `5.000 V` |
| `valid_rise_t` / `valid_fall_t` | `5.192 ms` / `15.453 ms` |
| `firmware.hex` size | `799 bytes` |
| Exit status | `0` (`32,569` data rows) |
