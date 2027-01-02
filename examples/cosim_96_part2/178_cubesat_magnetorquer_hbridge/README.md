# 178: CubeSat B-Dot Detumbling Magnetorquer H-Bridge Controller

VioAVR + VioMATRIXC co-simulation of an ATmega328P **B-dot detumbling controller** driving a spacecraft magnetorquer coil through a `5 V` H-bridge to damp satellite tumble.

## Architecture
- **H-Bridge & Coil**: `5 V` H-bridge (`DIR_P` PB1/`do9`, `DIR_N` PB2/`do10`, Timer1 `62.5 kHz` PWM) driving `L_mtq = 10 mH`, `R_mtq = 10 Ω`, `R_shunt = 0.5 Ω` (`L/R = 0.95 ms`).
- **Magnetometer Input**: `v_bdot` (centered at `2.5 V`) swings `+1.2 V` (`3.7 V`, `0..8 ms`) then `-1.2 V` (`1.3 V`, `8..16 ms`) into `ADC0` (`channel=16`).
- **B-Dot Law**: Firmware computes `u = -(200 * (adc - 512)) / 256` so dipole current opposes `dB/dt` (`~-357 mA` for `+dB/dt`, `~+357 mA` for `-dB/dt`).

## Build & Simulate
```bash
make all
make sim
```
