# Example 91: SpO2 Pulse Oximeter LED Multiplexer + TIA Receiver

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation time-multiplexing Red (`660 nm`, `PB0`) and IR (`940 nm`, `PB1`) LEDs in non-overlapping `~0.5 ms` slots (`Red -> Dark -> IR -> Dark`). An optical attenuation + ambient light photodiode model drives a TIA (`ADC0`). Firmware subtracts the Dark ambient baseline, asserts `VALID` (`PB3`), and outputs the demultiplexed Red/IR ratio via `OC1B` (`PB2`) PWM DAC.

## Build & Run

```bash
make all
make sim
```
