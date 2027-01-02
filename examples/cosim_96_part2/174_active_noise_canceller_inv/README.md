# Example 174: Active Noise Cancellation (ANC) Feedforward Anti-Noise Inverter

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of a **feedforward Active Noise Cancellation (ANC)** system inverting a `200 Hz` cabin engine hum and summing the anti-noise waveform at the earcup node.

## Topology & Key Components

- **Cabin Engine Hum**: `v_noise = 1.0 V * sin(2 * pi * 200 * t)` (`0.707 Vrms`).
- **Reference Microphone**: `v_ref = 2.5 V + v_noise` -> `avr_adc_bridge(channel=16 chip=0)` -> `PC0` / `ADC0`.
- **Anti-Noise Speaker Path**: **PB1 (`OC1A` / `do9`)** Timer1 Fast PWM (`62.5 kHz`) -> buffered 2nd-order RC reconstruction filter (`1k / 47 nF` per stage) -> DC-removed AC-coupled anti-noise signal `v_anti`.
- **Enable Gate**: `ANC_ON` (**PB0 / `do8`**), OFF during `0..~9.7 ms` and ON during `~9.7..25 ms`.
- **Earcup Acoustic Node**: `v_ear = v_noise + v_anti`.

## Firmware (`firmware.c`)

- **ADC0**: `1 MHz` ADC clock (prescaler `16`, `~13 us`/conversion) for minimal feedforward phase lag.
- **Timer1 Fast PWM Mode 14** (`ICR1 = 255`, prescaler `1`): `62.5 kHz` PWM centered at `OCR1A = 128` (`2.5 V`).
- Enables `ANC_ON` (`PB0`) after `650` loop iterations (`~9.68 ms`) and outputs `inv = 128 - (ADC - 512) / 8` clamped to `0..255`.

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

## Verified Simulation Metrics (`.tran 5u 25m 0 10u uic`)

| Metric | Value |
| --- | --- |
| `ear_off_rms` (`2m..9.5m`) | `0.707 V` |
| `ear_on_rms` (`15m..24.5m`) | `0.277 V` |
| `anc_on_t` | `9.684 ms` |
| `cancel_ratio` | `2.556x` |
| `cancel_db` | `8.15 dB` |
| `firmware.hex` size | `975 bytes` |
| Exit status | `0` (`37,380` data rows) |
