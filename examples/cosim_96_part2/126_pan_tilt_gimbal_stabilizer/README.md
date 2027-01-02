# Example 126: Camera Gimbal Active Roll Stabilizer

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of a **disturbance-rejecting camera gimbal roll stabilizer** counteracting a `40 Hz` sinusoidal hand-shake disturbance.

## Topology & Key Components

- **Disturbance Source**: `v_shake = 1.0 V * sin(2 * pi * 40 * t)` (`0.707 Vrms`).
- **Camera Horizon Angle**: `v_cam = 2.5 V + v_shake - v_gimbal` (centered at `2.5 V`).
- **Actuator Drive**: **PB1 (`OC1A` / `do9`)** Timer1 Fast PWM (`62.5 kHz`, `0..5 V`) -> RC low-pass actuator filter (`1k / 100 nF`, `IC=2.5 V`) -> `v_gimbal = v(pwm_filt) - 2.5 V`.
- **Horizon Sensor Feedback**: `v_cam` -> `avr_adc_bridge(channel=16 chip=0)` -> `PC0` / `ADC0`.

## Firmware (`firmware.c`)

- **ADC0**: `1 MHz` ADC clock (prescaler `16`, `~13 us`/conversion) to minimize digital phase lag.
- **Timer1 Fast PWM Mode 14** (`ICR1 = 255`, prescaler `1`): `62.5 kHz` PWM output centered at `OCR1A = 128` (`2.5 V`).
- **PI Stabilizer Loop**: Computes `err = ADC - 512`, updates anti-windup clamped integrator (`PI_SCALE = 64`), and outputs `cmd = err / 4 + integrator / 64`.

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

## Verified Simulation Metrics (`.tran 5u 40m 0 10u uic`, window `15m..40m`)

| Metric | Value |
| --- | --- |
| `shake_rms` | `0.707 V` |
| `cam_err_rms` (`v_cam - 2.5 V`) | `0.216 V` |
| `cam_avg` | `2.501 V` |
| `atten_ratio` | `3.274x` |
| `atten_db` | `10.30 dB` |
| `firmware.hex` size | `1048 bytes` |
| Exit status | `0` (`53,269` data rows) |
