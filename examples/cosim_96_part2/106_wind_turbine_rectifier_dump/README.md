# 106: Small Wind Turbine 3-Phase Rectifier & PWM Dump-Load Overvoltage Brake

VioAVR + VioMATRIXC co-simulation of a **3-phase PMSG wind turbine rectifier** with an ATmega328P-controlled **PWM resistive dump-load overvoltage brake**.

## Topology & Specifications
- **Generator**: 3-phase 150 Hz PMSG (120°-shifted AC sources) ramping from `10 Vpk` (`0..15 ms`) to `22 Vpk` (`20..40 ms`) through `2 ohm` stator resistance per phase.
- **Rectifier & DC Bus**: 6-diode bridge rectifier into `470 uF` bulk capacitor and `24 ohm` primary load.
- **Dump-Load Brake**: `4 ohm` resistive dump load switched by `SW_DUMP` driven from `PB1` (`do9` / `OC1A`) Timer1 Fast PWM (`4 kHz`).
- **Feedback & Status**: `Vbus / 6` divider (`50k / 10k`) feeds `ADC0` (`channel=16` via `avr_adc_bridge`); `GUST_BRAKE` asserted on `PB0` (`do8`).
- **Control Law**: Dump load OFF when `Vbus < 14.5 V`; proportional PWM ramp `0..100%` over `14.5..15.5 V` to clamp DC bus during wind gusts, with `14.3 V` hysteresis release.

## Build & Simulate
```bash
make all
make sim
```
