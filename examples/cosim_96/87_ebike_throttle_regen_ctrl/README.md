# 87: E-Bike 36V Traction Controller with Hall Throttle & Regenerative Braking

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of a bidirectional half-bridge e-bike motor controller.

## Hardware Overview
- **Battery**: `36 V`, `R_bat = 0.2 Ω`, `C_bus = 220 uF`
- **Half-Bridge**: Complementary `62.5 kHz` PWM (`PB1` / `do9` HS, `PB2` / `do10` LS) with `250 ns` dead-time
- **Hub Motor**: `R_a = 1.0 Ω`, `L_a = 1.5 mH`, `K_e = K_t = 0.15`, `J = 4e-5 kg·m²`
- **Rider Inputs**: Hall throttle on `ADC0` (`ch16`, `3.8 V → 0.8 V` at `6 ms`), brake lever on `PD2` (`di26`, HIGH `6..12 ms`)

## Firmware (`firmware.c`)
- Scales Hall throttle (`0.8..3.8 V`) to `0..80%` duty cycle during acceleration
- On brake lever press, drops duty to `35%` so motor back-EMF pumps regenerative braking current into the 36 V battery

## Build & Run
```bash
make
make sim
```
