# 164: Industrial Chemical Tank pH Neutralizer

VioAVR + VioMATRIXC co-simulation of an ATmega328P pH neutralization controller reading a high-impedance (`1M ohm`) glass electrode through a unity-gain JFET/op-amp buffer and driving mutually exclusive acid/base dosing pumps.

## Architecture
- **MCU**: ATmega328P @ 16 MHz (`firmware.c` -> `firmware.hex`)
- **Tank Model**: RC mixing tank starting acidic (`1.2 V`, pH 4.5), neutralized by `BASE_PUMP` (`PB0` / `do8`) and `ACID_PUMP` (`PB1` / `do9`), with an alkaline disturbance at `t = 12.0..13.5 ms` (`~3.8 V`).
- **Electrode Front-End**: `1M ohm` glass electrode source impedance + `1 pF` coax capacitance -> unity-gain buffer (`v_ph`) -> `ADC0` (`channel=16` via `avr_adc_bridge`).
- **Control**: Deadband hysteresis around `2.50 V` (pH 7.0, `ADC = 512`), asserting `PH_NEUTRAL` on `PB2` (`do10`) within `[2.34 V, 2.66 V]`.

## Build & Run
```bash
make        # compiles firmware.elf and firmware.hex
make sim    # runs ngspice batch co-simulation (circuit.cir)
```
