# 93: Differential-Drive Line-Follower Robot Closed-Loop Lateral PID Steering

VioAVR + VioMATRIXC co-simulation example steering a differential-drive line-follower robot smoothly back onto the track center (`y → 0 V`) using an ATmega328P (@ 16 MHz).

## Architecture
- **MCU (`firmware.c`)**:
  - **PB1 (`OC1A / do9`)** & **PB2 (`OC1B / do10`)**: Timer1 8-bit Fast PWM (**62.5 kHz**) driving left/right 9 V wheel motors
  - **ADC0 (`PC0`, ch 16)**: Reads differential IR reflectance sensor (`V_err = 2.5 V + y`)
  - Fixed-point PID steering law: `PWM_L = BASE - u`, `PWM_R = BASE + u`
- **Plant (`circuit.cir`)**:
  - Dual 9 V motor drivers with RC mechanical smoothing
  - Lateral kinematic integrator starting at `y = +1.5 V` (`dy/dt = 100 * (V_left - V_right)`)

## Build & Run
```bash
make all
make sim
```
