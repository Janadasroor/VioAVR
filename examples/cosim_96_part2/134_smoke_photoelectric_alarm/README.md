# Example 134: Photoelectric Smoke Detector (Pulsed IR + 3.2 kHz Piezo Horn)

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of a **photoelectric smoke detector** using ambient-subtracted synchronous IR chamber sampling, 2-sample alarm confirmation, and a `3.2 kHz` piezo horn driver.

## Topology & Key Components

- **Optical Smoke Chamber & TIA**:
  - `IR_LED` pulsed by **PB0 (`do8`)**.
  - `0.25 V` ambient background offset.
  - Smoke density enters at `t = 6.0 ms`, raising scattered light delta during IR pulses from **`0.30 V`** (clean air) to **`3.20 V`** (smoke).
  - Transimpedance amplifier output `v_photo` (`1k / 10 nF` filter) -> `avr_adc_bridge(channel=16 chip=0)` -> `PC0` / `ADC0`.
- **Alarm Outputs**:
  - **PB1 (`OC1A` / `do9`)**: `3.2 kHz` piezo horn driver (Timer1 CTC toggle mode, `OCR1A = 2499`).
  - **PB2 (`do10`)**: Latched `ALARM_OUT` status indicator.

## Firmware (`firmware.c`)

1. Samples `v_off` with `IR_LED` OFF (`ADC0`, prescaler `64`).
2. Pulses `IR_LED` ON for `120 us` settling, samples `v_on`, turns `IR_LED` OFF.
3. Computes ambient-subtracted `diff = v_on - v_off`.
4. Requires **2 consecutive detections** (`diff > 300`, `~1.46 V`) to latch `ALARM_OUT` HIGH and enable the `3.2 kHz` piezo horn on `PB1`.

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
| `vphoto_clean_pk` (`0..5.5m`) | `0.553 V` (`0.25 V` ambient + `0.30 V` scatter) |
| `vphoto_smoke_pk` (`6.5m..16m`) | `3.468 V` (`0.25 V` ambient + `3.22 V` scatter) |
| `vphoto_ambient` (`6.5m..16m`) | `0.248 V` |
| `alarm_trig_t` | `8.389 ms` |
| `buzzer_rms` (`12m..16m`) | `3.544 V` (`3.2 kHz` square wave) |
| `alarm_final` (`12m..16m`) | `5.000 V` |
| `firmware.hex` size | `893 bytes` |
| Exit status | `0` (`2,989` data rows) |
