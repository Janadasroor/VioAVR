# 186: USB-C PD Fast-Role VBUS Active Bleed-Discharge & Safe 5V Detach Controller

VioAVR + VioMATRIXC co-simulation of an ATmega328P **USB-C PD active VBUS bleed-discharge controller** that safely discharges a `20 V` rail below `5.0 V` upon source detach.

## Architecture
- **VBUS Rail**: `C_vbus = 100 µF` held at `20 V` during `0..3 ms`, disconnected at `t = 3 ms` (`CC` input `PD2` / `di26` drops LOW).
- **Active Bleed**: `R_bleed = 20 Ω` (`tau = 2.0 ms`) switched by `SW_BLEED` (`PB0` / `do8`).
- **Sensing & Safe Handshake**: `V_bus / 5` divider (`40k / 10k`) feeds `ADC0` (`channel=16`). Once `V_bus <= 5.0 V` (`<= 205` counts), the MCU opens `SW_BLEED` and latches `VSAFE5V` on `PB1` (`do9`).

## Build & Simulate
```bash
make all
make sim
```
