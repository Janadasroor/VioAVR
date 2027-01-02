# 100: Switched-Capacitor Negative Rail Charge Pump (+5V to -4.0V)

VioAVR + VioMATRIXC co-simulation of a regulated switched-capacitor inverting charge pump generating a **-4.0 V** op-amp supply rail from **+5 V** at **-20 mA** (`Rload = 200 ohm`).

## Architecture
- **MCU**: ATmega328P @ 16 MHz (`firmware.c` -> `firmware.hex`)
- **Pump Drive**: Timer1 Fast PWM (50 kHz, mode 14, `ICR1 = 319`) on `PB1` (`OC1A` / `do9`) driving a +5 V / 0 V push-pull stage into `Cfly = 4.7 uF`, Schottky clamp/rectifier diodes (`D1`, `D2`), and `Cout = 22 uF`.
- **Feedback**: Level-shifted divider `Vfb = 2.5 + 0.5 * Vneg` (`0.50 V` at `Vneg = -4.0 V`) feeding `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`).
- **Regulation**: Hysteretic pulse-skipping loop around `-4.0 V` (skip when `ADC <= 101`, resume when `ADC >= 104`).
- **Status**: `NEG_OK` asserted HIGH on `PB0` (`do8`) when `Vneg` remains within `[-4.30 V, -3.70 V]` (`ADC 72..133`).

## Build & Run
```bash
make        # compiles firmware.elf and firmware.hex
make sim    # runs ngspice batch co-simulation (circuit.cir)
```
