# Example 75: 24V Industrial Solenoid Peak-and-Hold Driver

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation driving a 24V industrial solenoid (`L = 20 mH`, `R = 12 Ω`) with a 25 kHz low-side PWM switch (`PB1`/`OC1A`), Schottky freewheel diode, and `0.5 Ω` current shunt (`ADC0`). After trigger on `PD2` (`t = 1 ms`), firmware applies 100% pull-in duty for `4 ms` and transitions to 35% holding duty.

## Build & Run

```bash
make all
make sim
```
