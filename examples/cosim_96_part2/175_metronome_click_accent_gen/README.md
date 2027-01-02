# Example 175: Digital Precision Metronome (4/4 Downbeat Accent & Woodblock Click)

4/4 precision metronome driving dual damped RLC acoustic woodblock resonators with tempo potentiometer control and downbeat LED pulse, co-simulated with VioAVR (`atmega328p` @ 16 MHz) and VioMATRIXC (`ngspice`).

## Overview

- **MCU (`atmega328p` @ 16 MHz)**:
  - **Timer1 CTC**: `10.0 kHz` tick (`100 µs` resolution, `OCR1A = 199`, `prescaler = 8`).
  - `ADC0` (`PC0`, `channel=16`): tempo pot `v_bpm` (`2.50 V → 40` ticks = `4.00 ms`/beat, full 4/4 measure = `16.0 ms`).
  - `PB0` (`do8`): `200 µs` excitation pulse on Beat 1 (Accent).
  - `PB1` (`do9`): `400 µs` excitation pulse on Beats 2–4.
  - `PB2` (`do10`): `BEAT1_LED` pulsed high for `1.0 ms` on every downbeat.
- **Acoustic Resonators**:
  - High woodblock (`2.0 kHz`): `R = 15 Ω`, `L = 10 mH`, `C = 0.633 µF` → mixed via `1 kΩ`.
  - Low woodblock (`1.0 kHz`): `R = 16 Ω`, `L = 20 mH`, `C = 1.266 µF` → mixed via `2 kΩ`.
  - Summing node `v_spk` (`R_spk = 10 kΩ`).

## Build & Verify

```sh
make all
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Metrics

| Beat / Window | `v_spk` Peak | `BEAT1_LED` Max |
| --- | --- | --- |
| Beat 1 Accent (`0..3m`) | **4.99 V** (@ 0.38 ms) | **5.00 V** |
| Beat 2 Normal (`4m..7m`) | **2.63 V** (@ 4.58 ms) | **0.00 V** |
| Measure 2 Downbeat (`16m..18m`) | **5.31 V** (@ 16.37 ms) | **5.00 V** |
