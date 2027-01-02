# 172: 2-Way Active Bi-Amp Audio Crossover & Thermal Limiter

VioAVR + VioMATRIXC co-simulation of a 2nd-order Linkwitz-Riley active audio crossover (`fc ≈ 800 Hz`) with ATmega328P envelope-based tweeter overload protection.

## Architecture
- **MCU**: ATmega328P @ 16 MHz (`firmware.c` -> `firmware.hex`)
- **Input**: Dual-tone audio (`200 Hz` bass `1 Vpk` + `2.5 kHz` treble `1 Vpk`, spiking to `3 Vpk` at `t = 10 ms`).
- **Crossover**: Cascaded buffered RC 2nd-order Linkwitz-Riley low-pass (`v_woof`) and high-pass (`v_tweet_raw`) at `fc = 796 Hz`.
- **Sensing**: Fast-charge/slow-decay envelope detectors feeding `ADC0` (`channel=16`, woofer) and `ADC1` (`channel=17`, pre-attenuator tweeter).
- **Protection**: On HF overload (`ADC1 >= 350` debounced), engages `-9.5 dB` (`1/3`) tweeter attenuator (`TW_LIMIT` on `PB0` / `do8`) and asserts `CLIP_LED` (`PB1` / `do9`).

## Build & Run
```bash
make        # compiles firmware.elf and firmware.hex
make sim    # runs ngspice batch co-simulation (circuit.cir)
```
