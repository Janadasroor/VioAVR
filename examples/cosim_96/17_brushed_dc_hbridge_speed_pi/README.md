# 17 — Brushed DC Motor H-Bridge Speed Controller (Tachometer PI)

VioAVR + VioMATRIXC closed-loop co-simulation using an **ATmega328P @ 16 MHz**.

## Overview
- **H-Bridge**: 24 V DC bus with complementary `SW_MOS` + `D_BODY` legs driven by Timer1 20 kHz phase-correct PWM (`ICR1 = 400`) on `PB1` (`OC1A`, forward) and `PB2` (`OC1B`, reverse/brake held LOW).
- **Motor Model**: Electromechanical analogy (`Ra = 1.2 Ω`, `La = 1.5 mH`, `Ke = 0.05 V/(rad/s)`, `Kt = 0.05 N·m/A`, `J = 1e-5 kg·m²`, `B = 2e-4 N·m·s/rad`).
- **Load Step**: `0.15 N·m` load torque step applied at `t = 10 ms`.
- **Feedback & Control**: Tachometer (`V_tach = ω / 100`, clamped `0..4.95 V`) into `avr_adc_bridge(channel=16 chip=0)` → ADC0 (`PC0`). Q8 fixed-point PI controller with conditional anti-windup targets **250 rad/s** (`2.50 V` / `512` ADC counts). Heartbeat on `PB3`.

## Build & Run
```bash
make all
make sim
```
