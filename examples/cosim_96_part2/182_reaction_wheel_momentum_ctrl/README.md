# Example 182: Spacecraft Attitude Reaction Wheel Speed Servo

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of a **spacecraft reaction wheel PI speed servo** with a `12 V` flywheel DC motor, dual-channel ADC setpoint/tachometer tracking, and a momentum desaturation request flag.

## Topology & Key Components

- **12 V Flywheel DC Motor**: `R = 4 ohm`, `L = 500 uH`, back-EMF `2.0 * v(v_rpm)`, driven by **PB1 (`OC1A` / `do9`)** Timer1 Fast PWM (`62.5 kHz`) scaled `0..12 V`.
- **High-Inertia Reaction Wheel**: Torque current `1.0 mA/A` into `C_j = 0.5 uF` with viscous drag `R_b = 4k` (`tau = 2.0 ms`) producing tachometer voltage `v_rpm`.
- **Dual-Channel `avr_adc_bridge` Feedback**:
  - `v_rpm` -> `ADC0` (`PC0`, `channel=16`, `chip=0`)
  - `v_cmd` (`2.0 V` -> `3.8 V` at `t = 10 ms`) -> `ADC1` (`PC1`, `channel=17`, `chip=0`)
- **Saturation Flag**: `DESAT_REQ` on **PB0 (`do8`)**, asserted HIGH when `v_rpm > 3.50 V`.

## Firmware (`firmware.c`)

- **ADC0 / ADC1**: `500 kHz` ADC clock (prescaler `32`, `~26 us`/conversion).
- **Timer1 Fast PWM Mode 14** (`ICR1 = 255`, prescaler `1`): `62.5 kHz` torque PWM.
- **PI Speed Regulator**: Computes `err = v_cmd - v_rpm`, updates anti-windup clamped integrator (`PI_SCALE = 32`), and outputs `duty = err / 2 + integrator / 32`.
- Asserts `DESAT_REQ` (`PB0`) when `ADC0 > 717` (`3.50 V`).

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

## Verified Simulation Metrics (`.tran 5u 22m 0 10u uic`)

| Metric | Value |
| --- | --- |
| `rpm_w1_avg` (`6m..9.5m`) | `1.999 V` (target `2.000 V`) |
| `rpm_w2_avg` (`17m..21.5m`) | `3.804 V` (target `3.800 V`) |
| `desat_t` | `11.075 ms` |
| `desat_final` (`17m..21.5m`) | `5.000 V` |
| `firmware.hex` size | `1228 bytes` |
| Exit status | `0` (`20,573` data rows) |
