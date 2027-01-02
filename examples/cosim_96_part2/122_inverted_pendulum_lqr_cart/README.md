# 122: Inverted Pendulum Cart-Pole Digital PD/LQR Upright Stabilizer

VioAVR + VioMATRIXC co-simulation of an ATmega328P **full-state PD/LQR digital stabilizer** balancing a linearized unstable inverted pendulum around `2.5 V` (`0 rad` upright).

## Plant & Controller
- **Unstable Plant**: Behavioral integrators modeling `d²theta/dt² = +omega0² * theta - k * u_cart + bump` (`omega0 = 250 rad/s`, `k = 80000`, `omega_s = 0.02 * omega`), initialized at `theta0 = +0.15 V` (`2.65 V` sensor voltage) with a `0.5 ms` bump impulse at `t = 12 ms`.
- **Bidirectional Drive**: Timer1 `62.5 kHz` H-bridge PWM on `PB1` (`U_POS` / `do9`) and `PB2` (`U_NEG` / `do10`), RC-filtered (`1k / 100nF`) into bipolar `u_cart`.
- **State Feedback**: `ADC0` (`channel=16`) reads `theta_v`; `ADC1` (`channel=17`) reads `omega_v`. Firmware computes `u = (Kp * theta_err + Kd * omega_err) >> 8` (`KP_Q8 = 1280`, `KD_Q8 = 160`).

## Build & Simulate
```bash
make all
make sim
```
