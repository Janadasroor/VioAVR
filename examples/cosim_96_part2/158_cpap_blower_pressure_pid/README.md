# Example 158: BiPAP / CPAP Respiratory Blower Pressure PI Controller

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of a **sleep-apnea CPAP blower pressure regulator** rejecting a `50 Hz` sinusoidal patient breathing flow disturbance.

## Topology & Key Components

- **12 V Blower Drive**: **PB1 (`OC1A` / `do9`)** Timer1 Fast PWM (`62.5 kHz`, `0..5 V`) scaled to `0..12 V` (`B_blow = 2.4 * v(pwm_drv)`).
- **RC Airway Mask Plenum**:
  - `R_blw = 1k` tubing resistance + `R_vent = 1k` mask exhalation vent leak (`R_th = 500 ohm`).
  - `C_mask = 2.2 uF` (`IC=2.5 V`, `tau = 1.1 ms`).
  - Target airway pressure: `v_cmh2o = 2.50 V` (`10 cmH2O`).
- **Breathing Disturbance**: `I_breath = 1.5 mApk @ 50 Hz` (would cause `±0.75 V` / `1.50 Vpp` open-loop swing).
- **Pressure Sensor Feedback**: `v_cmh2o` -> `avr_adc_bridge(channel=16 chip=0)` -> `PC0` / `ADC0`.

## Firmware (`firmware.c`)

- **ADC0**: `1 MHz` ADC clock (prescaler `16`, `~13 us`/conversion).
- **Timer1 Fast PWM Mode 14** (`ICR1 = 255`, prescaler `1`): `62.5 kHz` PWM, seeded at `OCR1A = 107` (`~42%`).
- **PI Pressure Regulator**: Computes `err = 512 - ADC`, updates anti-windup clamped integrator (`PI_SCALE = 16`), and drives `cmd = err / 2 + integrator / 16`.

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

## Verified Simulation Metrics (`.tran 5u 25m 0 10u uic`, window `10m..25m`)

| Metric | Value |
| --- | --- |
| `p_avg` | `2.506 V` (`10.02 cmH2O`) |
| `p_min` | `2.390 V` |
| `p_max` | `2.602 V` |
| `p_ripple` | `0.212 Vpp` (`~7.1x` / `17 dB` rejection vs `1.50 Vpp` open-loop) |
| `firmware.hex` size | `1077 bytes` |
| Exit status | `0` (`34,452` data rows) |
