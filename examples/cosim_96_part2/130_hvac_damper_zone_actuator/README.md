# 130: HVAC Multi-Zone Motorized Air Damper Servo & Room Temperature Regulator

VioAVR + VioMATRIXC co-simulation of an ATmega328P **PI room temperature regulator** modulating a motorized cooling air damper against an external solar heat load step.

## System Architecture
- **Thermal Room Model**: RC node `v_temp` (`C_room = 10 uF`, `R_loss = 200 ohm`, `tau = 2.0 ms`) referenced to `2.5 V` (`22 °C` setpoint), receiving an `8 mA` solar heat load step at `t = 8 ms` (`+1.6 V` uncompensated rise).
- **Motorized Damper Actuator**: Timer1 `62.5 kHz` PWM on `PB1` (`do9` / `OC1A`) -> `1k / 1 uF` RC actuator dynamics (`v_damper`, `0..5 V` = `0..100%` open) -> behavioral cooling current (`3.2 mA/V`).
- **Controller (`firmware.c`)**: Reads `v_temp` on `ADC0` (`channel=16`), runs a fixed-point Q8 PI loop (`KP_Q8 = 256`, `KI_Q8 = 16`) with conditional anti-windup to open the damper to `~50%` (`2.5 V`) and maintain `v_temp ≈ 2.50 V`.

## Build & Simulate
```bash
make all
make sim
```
