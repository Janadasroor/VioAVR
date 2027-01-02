# 114: Automated Semiconductor Curve Tracer (Diode I-V Sweep & Knee Voltage Extractor)

VioAVR + VioMATRIXC co-simulation of an ATmega328P **automated diode I-V curve tracer** that sweeps a silicon diode, computes live current across a `100 ohm` sense resistor, and latches the forward knee voltage (`Vf`) when `I_dut >= 1.0 mA`.

## Circuit & Architecture
- **Sweep DAC**: Timer1 Fast PWM Mode 14 (`62.5 kHz`) on `PB1` (`do9` / `OC1A`) -> `1k / 470nF` RC filter -> unity buffer -> `R_sense = 100 ohm` -> silicon diode `D_DUT` (`Is=1e-14, N=1.0, Rs=0.5`).
- **Dual-Channel Sensing**: `ADC0` (`channel=16`) samples `V_dut`; `ADC1` (`channel=17`) samples `V_drive`. Firmware computes `I_dut = (V_drive - V_dut) / 100`.
- **Knee Latch Outputs**: When `V_drive - V_dut >= 21` ADC counts (`~0.100 V`, `1.0 mA`), firmware latches `V_dut` onto `VF_OUT` PWM (`PB2` / `do10` / `OC1B`) and asserts `KNEE_FOUND` on `PB0` (`do8`).

## Build & Simulate
```bash
make all
make sim
```
