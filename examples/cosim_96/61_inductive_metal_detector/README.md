# 61: Pulse-Induction (PI) Metal Detector with Eddy-Current Decay Sampling

VioAVR + VioMATRIXC co-simulation example detecting a metallic target via coupled eddy-current decay lengthening using an ATmega328P (@ 16 MHz).

## Architecture
- **MCU (`firmware.c`)**:
  - **PB0 (`do8`)**: Generates a `100 µs` coil excitation pulse every `~1.0 ms`
  - **ADC0 (`PC0`, ch 16)**: Samples the amplified flyback decay voltage `~60 µs` after MOSFET turn-off
  - **PB1 (`do9`)**: Asserts `METAL_DETECT` when decay tail exceeds baseline threshold (`ADC > 60`)
- **Analog Stage (`circuit.cir`)**:
  - `12 V` search coil (`L_coil = 300 µH`, `R_coil = 2 Ω`, `R_damp = 470 Ω`)
  - Coupled eddy-current target loop (`L_target = 100 µH`, `R_target = 1 Ω`, `K = 0.35`) switched in at `t = 5 ms`

## Build & Run
```bash
make all
make sim
```
