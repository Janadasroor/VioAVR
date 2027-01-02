# 156: Electrochemical Blood Glucometer Potentiostat & TIA Reader

VioAVR + VioMATRIXC co-simulation of an ATmega328P blood glucometer generating a `0.40 V` chronoamperometry bias DAC, reading an enzyme test-strip Randles cell via a `100k` transimpedance amplifier, and latching the glucose result after Cottrell decay settling.

## Architecture
- **MCU**: ATmega328P @ 16 MHz (`firmware.c` -> `firmware.hex`)
- **Bias DAC**: Timer1 Fast PWM (`16 kHz`, mode 14, `ICR1 = 999`, `8%` duty) on `PB1` (`OC1A` / `do9`) -> 2-stage RC filter -> buffered `0.40 V` excitation.
- **Test Strip (Randles Cell)**: Switches wet at `t = 4 ms` with `R_sol`/`C_dl` double-layer charging spike, Cottrell diffusion transient (`tau = 2.2 ms`), and steady-state Faradaic glucose current (`~20 uA`).
- **TIA & Readout**: `Rf = 100k` TIA feeds `ADC0` (`channel=16` via `avr_adc_bridge`). Firmware detects wetting (`v_tia > 0.5 V`), waits `8.0 ms` for Cottrell decay, latches the glucose PWM readout on `PB2` (`OC1B` / `do10`), and asserts `READ_DONE` on `PB0` (`do8`).

## Build & Run
```bash
make        # compiles firmware.elf and firmware.hex
make sim    # runs ngspice batch co-simulation (circuit.cir)
```
