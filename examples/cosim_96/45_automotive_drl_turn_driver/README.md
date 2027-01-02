# 45: Automotive DRL / Turn-Signal Dual-Mode LED Driver with Open-Load Detection

VioAVR + VioMATRIXC co-simulation example driving dual white DRL / amber turn-signal LED arrays from a 13.8 V automotive rail with an ATmega328P (@ 16 MHz).

## Architecture
- **MCU (`firmware.c`)**:
  - **PB1 (`OC1A / do9`)**: Timer1 8-bit Fast PWM (62.5 kHz) — 100% brightness in DRL mode, auto-dimmed to 25% when Turn Signal (`PD2 / di26`) is HIGH
  - **PB0 (`do8`)**: Flashes amber turn-signal LED array (1.5 ms ON / 0.5 ms OFF) starting at `t = 4 ms`
  - **ADC0 (`PC0`, ch 16)**: Monitors `1 Ω` shunt during ON pulses; latches **`LAMP_FAULT` (PB2 / `do10`)** on open-load fault at `t = 9 ms`
- **Power Stage (`circuit.cir`)**:
  - `13.8 V` battery rail, 3× series white DRL LEDs (`12 Ω`), 3× series amber LEDs (`10 Ω` + `1 Ω` shunt + fault switch opening at `t = 9 ms`)

## Build & Run
```bash
make all
make sim
```
