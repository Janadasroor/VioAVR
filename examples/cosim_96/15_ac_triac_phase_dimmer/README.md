# 15: 120Vrms / 60Hz Zero-Cross Detected Phase-Angle AC TRIAC Dimmer

VioAVR + VioMATRIXC co-simulation example featuring an ATmega328P (@ 16 MHz) performing phase-angle dimming on a 120 Vrms / 60 Hz AC resistive lamp load (100 Ω).

## Architecture
- **MCU (`firmware.c`)**:
  - `INT0` (PD2, `di26`) detects zero-cross pulses on rising edge
  - `ADC0` (PC0, `channel=16`) samples analog dimmer setpoint (`1.5 V` dim → `3.5 V` bright)
  - Timer1 CTC mode (`prescaler=64`, `4 µs/tick`) arms the firing delay and outputs a `200 µs` gate pulse on **PB1 (`do9`)**
- **Power Stage (`circuit.cir`)**:
  - `120 Vrms / 60 Hz` AC source (`169.7 V` pk)
  - Zero-cross detector B-source pulsing high for `|V(ac)| < 10 V` into `adc_bridge`
  - Behavioral latching TRIAC (`SW_TRIAC`) driving `100 Ω` lamp load

## Build & Run
```bash
make all
make sim
```
