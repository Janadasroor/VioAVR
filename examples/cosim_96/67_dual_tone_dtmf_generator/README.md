# Example 67: Dual-Tone Multi-Frequency (DTMF) Generator

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC co-simulation synthesizing DTMF key `'5'` (`770 Hz + 1336 Hz`) using dual 16-bit DDS phase accumulators into 62.5 kHz Fast PWM on `PB1` (`OC1A`), filtered by a 2nd-order 3.4 kHz telecom voice-band LPF (`R = 1k`, `C = 47nF`) and AC-coupled into a `600 Ω` telephone line load.

## Build & Run

```bash
make all
make sim
```
