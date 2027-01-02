# 69: BTL H-Bridge Resonant Piezo Transducer Alarm Driver (4 kHz)

VioAVR + VioMATRIXC co-simulation example driving a Butterworth-Van Dyke (BVD) piezo buzzer equivalent model in anti-phase Bridge-Tied Load (BTL) push-pull mode using an ATmega328P (@ 16 MHz).

## Architecture
- **MCU (`firmware.c`)**:
  - Timer1 Mode 8 Phase-and-Frequency-Correct PWM (`ICR1 = 2000` → **4.000 kHz**)
  - Anti-phase **PB1 (`OC1A / do9`)** and **PB2 (`OC1B / do10`)** deliver **10 Vpp** across the piezo
  - Siren cadence: `4 ms` burst, `2 ms` silent gap
- **BVD Piezo Model (`circuit.cir`)**:
  - `C_0 = 20 nF` parallel with motional branch `L_m = 158 mH`, `C_m = 10 nF`, `R_m = 150 Ω` (`f_s ≈ 4.00 kHz`)

## Build & Run
```bash
make all
make sim
```
