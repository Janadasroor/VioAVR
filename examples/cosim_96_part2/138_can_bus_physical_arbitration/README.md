# 138: CAN Bus Physical-Layer Wired-AND Arbitration & Contention Detector

VioAVR + VioMATRIXC co-simulation of a **60-ohm terminated differential CAN bus** with real-time wired-AND arbitration between an ATmega328P node and a higher-priority competing SPICE node.

## Architecture
- **Differential Bus**: Split `30 ohm + 30 ohm` termination centered at `2.5 V` (recessive `Vdiff = 0.0 V`; dominant `3.5 V / 1.5 V`, `Vdiff = 2.0 V`).
- **Node A (ATmega328P)**: Drives `TX_DOM` on `PB0` (`do8`) with Timer1 `200 us` bit timing and `100 us` mid-bit sampling on `RX_BUS` (`PD2` / `di26`).
- **Node B (Competing SPICE Node)**: Forces a dominant bit during `t = 1.2..1.6 ms` while the MCU transmits a recessive bit (`1`).
- **Contention Detection**: Upon reading dominant (`0`) during its recessive slot, the MCU immediately backs off `TX_DOM` and asserts `ARB_LOST` on `PB1` (`do9`).

## Build & Simulate
```bash
make all
make sim
```
