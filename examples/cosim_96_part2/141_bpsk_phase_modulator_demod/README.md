# 141 — BPSK Phase-Reversal Modulator & Coherent Demodulator

Real-world VioAVR + VioMATRIXC co-simulation of a **20 kHz BPSK phase-reversal modulator and coherent multiplier demodulator** with symbol recovery on an **ATmega328P @ 16 MHz**.

## Topology & Control

- **Carrier**: `20 kHz` sinusoid (`1.0 Vpk`, `V_carr`)
- **Modulator**: `TX_BIT` (`PB0` / `do8`) toggles every `2 ms` (Timer0 CTC `1 ms` tick), switching the carrier between `0°` (`+sin`, bit `1`) and `180°` (`-sin`, bit `0`)
- **Channel Filter**: RC bandpass (`C_hp = 10 nF`, `R_hp = 8.2 kΩ`, `R_lp = 330 Ω`, `C_lp = 10 nF`)
- **Coherent Demodulator**: Multiplier `B_mix` (`2.5 + 3.0 * v_chan * v_carr`) followed by a 2nd-order baseband LPF (`2 × (1 kΩ, 33 nF)`, `f_c ≈ 4.82 kHz`) → `v_demod`
- **Symbol Recovery**: `ADC0` (`PC0`, `channel=16`, `chip=0`) samples `v_demod` with Schmitt-trigger hysteresis (`≥ 3.0 V` → `RX_BIT = 1`, `≤ 2.0 V` → `RX_BIT = 0`) and drives `PB1` (`do9`).

## Build & Run

```bash
make
../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Results (`.tran 2u 12m 0 4u uic`)

| Symbol Window | `v_demod` Avg | `TX_BIT` (`PB0`) | `RX_BIT` (`PB1`) |
|---|---:|---:|---:|
| Bit 1 (`4.5m..5.8m`) | `3.20775 V` | `5.00000 V` | `5.00000 V` |
| Bit 0 (`6.5m..7.8m`) | `1.79224 V` | `0.00000 V` | `0.00000 V` |

`firmware.hex`: `934` bytes (zero compiler warnings with `-O2 -Wall -Wextra`).
