# 23: DC Motor Current / Torque Control Loop with Low-Side Shunt Sensing

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of a closed-loop DC motor armature current controller.

## Hardware Overview
- **Chopper**: 24 V DC supply, high-side `SW_MOS` driven by `PB1` (`OC1A` / `do9`) at 40 kHz, freewheeling Schottky diode `D_fw` to ground
- **Motor Armature**: `Ra = 1.5 Ω`, `La = 2 mH`, back-EMF `B_emf = 6.0 V`
- **Current Sensing**: `0.2 Ω` low-side shunt + `5×` sense amp (`1.0 V/A`) → `avr_adc_bridge(channel=16 chip=0)` (`ADC0` / `PC0`)
- **Reference**: PWL `1.5 A → 3.0 A` step at `t = 5 ms` → `avr_adc_bridge(channel=17 chip=0)` (`ADC1` / `PC1`)

## Firmware (`firmware.c`)
- Timer1 Fast PWM (Mode 14, `ICR1 = 399`) at **40 kHz** on `PB1` (`OC1A`)
- Fixed-point PI controller (`Kp = 1/8`, `Ki = 1/16` per dual-ADC cycle) with anti-windup clamping (`MAX_DUTY = 90%`)

## Build & Run
```bash
make
make sim
```
