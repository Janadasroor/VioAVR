# 40: Window Voltage Supervisor with Hysteresis Brownout & Reset Holdoff

Co-simulation example coupling **VioAVR** (`atmega328p` @ 16 MHz) and **VioMATRIXC** (`ngspice`).

## Overview
- **Monitored Rail**: 3.3 V system rail (`V_mon` PWL: `0 → 3.3 V` by `2 ms`, brownout sag to `2.6 V` at `5–7 ms`, recovery by `7.5 ms`, OV spike to `3.85 V` at `11–12 ms`) sensed directly on `ADC0` (`channel=16`).
- **Window Thresholds** (`AVCC = 5.0 V`, 10-bit ADC):
  - **UVLO**: trip `< 2.95 V` (`604`), release `> 3.10 V` (`634`) hysteresis.
  - **OVLO**: trip `> 3.65 V` (`747`), release `< 3.55 V` (`726`) hysteresis.
- **Outputs**:
  - `PB0` (`do8`): active-low `nRESET` with a `1.5 ms` Timer0 CTC deglitch/holdoff timer (`15 × 100 µs`).
  - `PB1` (`do9`): fault indicator (`HIGH` during active UVLO/OVLO faults).

## Build & Run
```bash
make all
make sim
```
