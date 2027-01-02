# 01 — 24V→5.0V Synchronous Buck Converter (Digital PI Control & Soft-Start)

VioAVR + VioMATRIXC closed-loop co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **Power Stage**: 24 V input, complementary `SW_MOS` + body diodes, 100 µH inductor, 100 µF output capacitor with ESR.
- **Load**: 10 Ω base load (0.5 A @ 5 V) with a dynamic step to 5 Ω (1.0 A) at `t = 3.5 ms`.
- **Feedback**: 10 kΩ / 10 kΩ divider (`Vout / 2`) into `avr_adc_bridge(channel=16 chip=0)` → ADC0 (`PC0`).
- **Firmware**:
  - Timer1 complementary phase-correct PWM at 40 kHz (`ICR1 = 200`) on `PB1` (`OC1A`, high-side) and `PB2` (`OC1B`, low-side) with 500 ns dead-time (`DEADTIME = 8`).
  - Soft-start reference ramp to 5.0 V (`512` ADC counts) over ~1.6 ms.
  - Q8 fixed-point PI voltage-mode compensator with conditional anti-windup.
  - Control-loop heartbeat toggle on `PB3`.

## Build & Run
```bash
make all
make sim
```
