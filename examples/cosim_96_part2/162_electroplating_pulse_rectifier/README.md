# 162: Pulse-Reverse Electroplating Bath Current Controller

VioAVR + VioMATRIXC co-simulation of an ATmega328P **pulse-reverse electroplating current controller** alternating between `4 ms` forward deposition (`+1.5 A`) and `1 ms` reverse stripping (`-1.0 A`).

## Architecture
- **12 V H-Bridge**: Timer1 `62.5 kHz` PWM on `PB1` (`FWD` / `do9`) and `PB2` (`REV` / `do10`) driving a `1 mH` filter inductor and electroplating cell (`R_bath = 4 Ω`, `C_dl = 10 µF`, `R_shunt = 0.5 Ω`).
- **Bidirectional Current Sense**: `2.5 V + 0.5 * I_bath` feeds `ADC0` (`channel=16`).
- **Timing & Control**: Timer0 (`64 µs/tick`) schedules `4.03 ms` forward / `1.02 ms` reverse cycles with independent Q8 PI integrators and asserts `REV_PULSE` on `PB0` (`do8`) during reverse intervals.

## Build & Simulate
```bash
make all
make sim
```
