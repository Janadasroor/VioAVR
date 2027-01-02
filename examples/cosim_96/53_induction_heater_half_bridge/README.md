# 53: Series-Resonant Half-Bridge Induction Heater (50 kHz)

VioAVR + VioMATRIXC co-simulation example driving a 48 V half-bridge series-resonant induction heater (`L_coil = 40 µH`, `C_res = 250 nF`, `f_r ≈ 50.3 kHz`, `R_work = 2.0 Ω`) with an ATmega328P (@ 16 MHz).

## Architecture
- **MCU (`firmware.c`)**:
  - Timer1 Mode 8 Phase-and-Frequency-Correct PWM on **PB1 (`OC1A / do9`)** and complementary **PB2 (`OC1B / do10`)** with 250 ns deadtime
  - **ADC0 (`PC0`, ch 16)** reads current-transformer envelope feedback
  - Starts above resonance (`~70 kHz`, `ICR1 = 114`) and sweeps down toward resonance (`~55 kHz`, `ICR1_MAX = 152`) to regulate coil heating current
- **Power Stage (`circuit.cir`)**:
  - 48 V DC bus, half-bridge switches (`SW_HB`), `L_coil = 40 µH`, `C_res = 250 nF`, `R_work = 2.0 Ω`, CT + RC envelope rectifier

## Build & Run
```bash
make all
make sim
```
