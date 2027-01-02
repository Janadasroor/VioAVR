# 148: Automotive 12V Heated Seat Carbon-Mat PWM Controller

VioAVR + VioMATRIXC co-simulation of an ATmega328P automotive seat heater controller driving a `4 ohm` carbon mat from a `12 V` battery with NTC thermistor feedback and over-temperature safety cutoff.

## Architecture
- **MCU**: ATmega328P @ 16 MHz (`firmware.c` -> `firmware.hex`)
- **Heater Stage**: `12 V` battery -> `4 ohm` carbon mat -> low-side MOSFET switch driven by Timer1 Fast PWM (`10 kHz`, mode 14, `ICR1 = 1599`) on `PB1` (`OC1A` / `do9`).
- **Thermal Model**: RC seat cushion starting cold at `1.0 V`, reaching `40 C` setpoint at `3.0 V` (`50%` steady-state duty, `18 W` / `1.5 A`).
- **Sensing**: Exponential NTC thermistor divider (`5.0 V` pull-up, `R0 = 10k` at `3.0 V`) feeding `ADC0` (`channel=16` via `avr_adc_bridge`).
- **Control**: `100%` rapid warm-up until near setpoint, then PI PWM regulation to `v_temp = 3.0 V` with over-temp cutoff (`ADC < 307`) and `WARM_OK` indicator on `PB0` (`do8`).

## Build & Run
```bash
make        # compiles firmware.elf and firmware.hex
make sim    # runs ngspice batch co-simulation (circuit.cir)
```
