# Example 118: Controlled Analog Peak-and-Hold Capture Circuit

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of a **precision analog peak-and-hold detector** with windowed acquisition, PWM DAC readout latch, and AVR-controlled MOSFET reset between transient pulses.

## Topology & Key Components

- **Transient Pulse Train**: Two `300 us` wide pulses (`V_p1 = 2.2 V` at `t = 2.0 ms`, `V_p2 = 3.8 V` at `t = 8.0 ms`).
- **Precision Peak Detector**: Behavioral high-gain op-amp (`0..5 V` rail-limited `tanh` stage) + low-leakage diode `D_pk` + `C_hold = 100 nF` (`R_leak = 10 Mohm`).
- **Reset Switch (`RST_SW`)**: AVR-controlled MOSFET switch (`Ron = 10 ohm`, `Roff = 1 Gohm`) driven by **PB0 (`do8`)**.
- **Feedback**: `Vhold` -> `avr_adc_bridge(channel=16 chip=0)` -> `PC0` / `ADC0`.
- **PWM DAC Readout (`PEAK_DAC`)**: **PB1 (`OC1A` / `do9`)** Fast PWM (`62.5 kHz`) -> RC low-pass filter (`1k / 100 nF`) -> `vdac_filt`.

## Firmware (`firmware.c`)

1. **ARMED**: Polls `ADC0` until `Vhold > 100` (`~0.49 V`).
2. **HOLD_WAIT**: Waits `~1.8 ms` (`34` ADC samples) while tracking the maximum ADC code.
3. **LATCH**: Writes `peak >> 2` to `OCR1A` (`PEAK_DAC`, `ICR1 = 255`).
4. **RESET**: Drives `PB0` HIGH for `~0.5 ms` (`10` ADC samples) to discharge `C_hold` to `0 V`, confirms `ADC < 40`, and re-arms cleanly for the next pulse.

## Build & Verify

```bash
make all
make sim
```

Or directly:

```bash
/usr/bin/avr-gcc -mmcu=atmega328p -O2 -Wall -Wextra -o firmware.elf firmware.c
/usr/bin/avr-objcopy -O ihex -R .eeprom firmware.elf firmware.hex
timeout 60 ../../../../VioMATRIXC/build-console/src/ngspice -b circuit.cir
```

## Verified Simulation Metrics (`.tran 2u 14m 0 4u uic`)

| Metric | Value |
| --- | --- |
| `vhold_pk1` (`2.2m..3.5m`) | `2.199 V` |
| `vhold_rst` (`5m..6.5m`) | `3.66 mV` (`0.00366 V`) |
| `vhold_pk2` (`8.2m..9.5m`) | `3.796 V` |
| `dac_pk1` (`5m..6.5m`) | `2.163 V` |
| `dac_pk2` (`11m..14m`) | `3.820 V` |
| `dac_step` (`dac_pk2 - dac_pk1`) | `+1.657 V` |
| `firmware.hex` size | `987 bytes` |
| Exit status | `0` (`17,397` data rows) |
