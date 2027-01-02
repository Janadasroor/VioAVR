# 85: Drive-by-Wire Electronic Throttle Control (ETC) H-Bridge Servo

VioAVR + VioMATRIXC co-simulation example implementing a dual-TPS safety-checked Electronic Throttle Control (ETC) servo using an ATmega328P (@ 16 MHz).

## Architecture
- **MCU (`firmware.c`)**:
  - **PB1 (`OC1A / do9`)** & **PB2 (`OC1B / do10`)**: Timer1 8-bit Fast PWM (**62.5 kHz**) driving a 12 V H-bridge
  - **ADC0–ADC2 (`PC0–PC2`, ch 16–18)**: `TPS1`, complementary `TPS2`, and pedal setpoint (`25% / 1.5 V → 75% / 3.5 V` at `t = 6 ms`)
  - **PB0 (`do8`)**: `TPS_OK` flag asserting HIGH when `|TPS1 + TPS2 - 5.0 V| < 0.30 V`
- **Plant (`circuit.cir`)**:
  - 12 V H-bridge, DC motor (`R_a = 2 Ω`, `L_a = 1 mH`, `K_e = K_t = 0.05`), return spring toward idle (`0.5 V`), complementary TPS B-sources

## Build & Run
```bash
make all
make sim
```
