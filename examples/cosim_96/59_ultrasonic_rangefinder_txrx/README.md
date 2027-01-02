# Example 59: 40 kHz Ultrasonic Time-of-Flight (ToF) Rangefinder

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of an ultrasonic TX burst generator, resonant RLC transducer (`f_0 = 40 kHz`), acoustic delay-line echo (`T_delay = 2.91 ms`, target `d = 0.50 m` at `343 m/s`), receiver envelope detector + comparator (`PD2` / `INT0`), and Timer1 ToF capture outputting a proportional distance voltage via `OC1B` (`PB2`) PWM DAC (`5 V/m`) plus `ECHO_VALID` (`PB0`).

## Build & Run

```bash
make all
make sim
```
