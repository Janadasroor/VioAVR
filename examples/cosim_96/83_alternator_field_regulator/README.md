# Example 83: Automotive 14.4V Alternator Rotor Field-Current Regulator

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation of an automotive alternator with rotor field coil (`L_f = 10 mH`, `R_f = 4 Ω`), behavioral stator generator (`V_gen = 8.0 * I_field`), rectifier + `0.1 Ω` stator impedance, 12V battery + `1000 µF` bus capacitor (`IC = 13.5 V`), and a `5 A -> 20 A` load step at `t = 6 ms`. A PI loop on `ADC0` (`V_bus / 4`) modulates `PB1` (`OC1A`) field PWM to regulate `V_bus` at `14.4 V`.

## Build & Run

```bash
make all
make sim
```
