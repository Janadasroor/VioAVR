# 35: 3-Rail FPGA/SoC Power-Up Sequencer (3.3V→1.8V→1.0V)

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC closed-loop co-simulation of a **3-rail FPGA/SoC power-up sequencer with monotonic PGOOD handshake**.

## Architecture
- **Rails & Switches**: Regulated `3.3 V`, `1.8 V`, and `1.0 V` supplies switched via `SW_MOS` (`EN_3V3 = PB0/do8`, `EN_1V8 = PB1/do9`, `EN_1V0 = PB2/do10`) into RC-slewed loads (`100 Ω`, `4.7 µF`, `τ = 0.47 ms`).
- **Sensing**: Direct rail sensing via `avr_adc_bridge` into `ADC0` (`ch16`, 3.3 V), `ADC1` (`ch17`, 1.8 V), and `ADC2` (`ch18`, 1.0 V).
- **Firmware (`firmware.c`)**: Enables `3.3 V`, waits for `≥3.00 V` + 1 ms margin; enables `1.8 V`, waits for `≥1.65 V` + 1 ms margin; enables `1.0 V`, waits for `≥0.92 V`, then asserts `SYS_PGOOD` on `PB3` (`do11`).

## Files
- `firmware.c` — AVR C power-up sequencer firmware
- `firmware.elf` / `firmware.hex` — Compiled ATmega328P binaries
- `circuit.cir` — SPICE netlist and transient timing measurement script (`.tran 5u 12m 0 10u`)
- `.spiceinit` — Relative code-model loader
- `Makefile` — Build and simulation targets

## Build & Run
```bash
make all
make sim
```
