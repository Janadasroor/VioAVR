# 116: In-Circuit Electrolytic Capacitor ESR Health Tester

VioAVR + VioMATRIXC co-simulation of an ATmega328P in-circuit ESR meter injecting 50 kHz square pulses into a `100 uF` electrolytic capacitor whose ESR switches from healthy (`0.2 ohm`) to degraded (`8.0 ohm`) at `t = 5 ms`.

## Architecture
- **MCU**: ATmega328P @ 16 MHz (`firmware.c` -> `firmware.hex`)
- **Excitation**: Timer1 Fast PWM (`50 kHz`, `50%` duty) on `PB1` (`OC1A` / `do9`) through `R_exc = 50 ohm` and `C_cpl = 10 uF`.
- **DUT**: `100 uF` capacitor with switched ESR (`0.2 ohm` for `0..5 ms`, `8.0 ohm` for `5..10 ms`).
- **Measurement**: `10x` amplifier + precision diode peak detector feeding `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`).
- **Outputs**: `CAP_GOOD` (`PB0` / `do8`) and `ESR_FAULT` (`PB2` / `do10`) with debounced hysteresis (`ADC >= 200` fault, `ADC <= 160` good).

## Build & Run
```bash
make        # compiles firmware.elf and firmware.hex
make sim    # runs ngspice batch co-simulation (circuit.cir)
```
