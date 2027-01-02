# Example 160: Medical Diagnostic Ultrasound Bipolar HV Pulser & Echo Time-of-Flight Receiver

VioAVR + VioMATRIXC co-simulation example using an **ATmega328P @ 16 MHz**.

## Overview

- **Bipolar ±24 V Pulser Half-Bridge**: High-side `TX_P` (`PB0`/`do8`) and low-side `TX_N` (`PB1`/`do9`) switches with HV catch diodes (`D_txp`, `D_txn`) clamping inductive flyback to the `±24 V` rails.
- **BVD Piezo Transducer Model**: Series motional branch (`Ls = 500 uH`, `Cs = 20 nF`, `Rs = 20 ohm`, `f0 ≈ 50.3 kHz`) in parallel with static capacitance (`C0 = 10 nF`) and `1k` damping resistor.
- **TX Burst & Blanking**: Timer1 CTC Mode 4 (`100 kHz`, `10 us` exact tick) fires a break-before-make 3-cycle `50 kHz` bipolar burst at `t = 1.00–1.06 ms` and blanks receiver processing until `t = 2.00 ms`.
- **Echo Receiver & TOF Measurement**: `R_lim = 10k` and antiparallel clamping diodes protect the LNA front-end during TX. A damped `50 kHz` acoustic tissue echo arrives at `t = 3.50 ms` on `v_echo` (`ADC0`, `channel=16`, `2.5 V` mid-rail). Upon crossing `|ADC0 - 512| >= 160`, the firmware latches `ECHO_DET` (`PB2`/`do10`) HIGH and outputs proportional Time-of-Flight depth PWM on `PB3` (`OC2A`/`do11`, Timer2 `7.81 kHz` Fast PWM).

## Build & Run

```bash
make        # compiles firmware.c -> firmware.elf -> firmware.hex (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (timeout 60)
```

## Verified Metrics (`.tran 1u 6m 0 2u uic`)

| Metric | Window / Event | Value |
| --- | --- | --- |
| `tx_pos_pk` / `tx_neg_pk` | `0.9–1.5 ms` | `+24.93 V` / `-25.00 V` |
| `echo_max_v` / `echo_min_v` | `3.3–4.0 ms` | `3.98 V` / `1.23 V` |
| `echo_det_t` | `ECHO_DET` rising edge | `3.51 ms` (`10.5 us` after arrival) |
| `depth_pwm_hi` | `4.0–5.9 ms` | `2.44 V` (~`50%` duty for `2.5 ms` TOF) |
