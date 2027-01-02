# 132: Smart HEPA Air Purifier (PM2.5 Sensor & Auto-Turbo Fan Controller)

VioAVR + VioMATRIXC co-simulation of an ATmega328P air purifier responding to a simulated cooking smoke PM2.5 spike with closed-loop HEPA filtration decay.

## Architecture
- **MCU**: ATmega328P @ 16 MHz (`firmware.c` -> `firmware.hex`)
- **Fan Stage**: `12 V` buck/PWM BLDC fan stage driven by Timer1 Fast PWM (`50 kHz`, mode 14, `ICR1 = 319`) on `PB1` (`OC1A` / `do9`).
- **PM2.5 Model**: Clean baseline (`0.8 V`), cooking smoke spike (`4.0 V` at `t = 6.0..6.8 ms`), and HEPA airflow-proportional decay feeding `ADC0` (`channel=16` via `avr_adc_bridge`).
- **Control**: Hysteretic 3-speed fan mapping — Quiet (`25%`), Medium (`60%`), Turbo (`95%`) — asserting `AQI_ALERT` on `PB0` (`do8`) during Turbo/high PM2.5.

## Build & Run
```bash
make        # compiles firmware.elf and firmware.hex
make sim    # runs ngspice batch co-simulation (circuit.cir)
```
