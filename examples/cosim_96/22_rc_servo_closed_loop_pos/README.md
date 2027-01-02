# 22: Analog RC Servo Closed-Loop Position Controller

Closed-loop VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC (`ngspice`) co-simulation of an analog RC servo with potentiometer position feedback and PD control.

## Architecture
- **Setpoint & Feedback**: `ADC0` (`channel=16 chip=0`) reads a PWL position command stepping from `1.5 V` to `3.5 V` at `t = 8 ms`. `ADC1` (`channel=17 chip=0`) reads the clamped potentiometer voltage `V_pot = clamp(0, 5, theta)`.
- **Actuator**: 6 V H-bridge driven at `20 kHz` (Timer1 Mode 10 Phase-Correct PWM, `ICR1 = 400`) by `PB1`/`do9` (CW) and `PB2`/`do10` (CCW), coupled to a geared DC motor model with back-EMF, inertia, viscous damping, and shaft angle integrator `theta`.
- **Control (`firmware.c`)**: Fixed-point PD regulator alternating between `ADC0` and `ADC1` in `ISR(ADC_vect)`.

## Build & Run
```sh
make
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```
