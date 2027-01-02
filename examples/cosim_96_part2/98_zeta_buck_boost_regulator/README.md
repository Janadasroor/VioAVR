# 98: ZETA Non-Inverting Buck-Boost Converter (9V/18V -> 12.0V)

VioAVR + VioMATRIXC co-simulation of a closed-loop **ZETA non-inverting buck-boost converter** regulated by an ATmega328P at 16 MHz.

## Topology & Specifications
- **Input Voltage (`V_in`)**: PWL stepping from `9 V` (boost mode, `0..5 ms`) to `18 V` (buck mode, `5..10 ms`).
- **Output Voltage (`V_out`)**: Regulated to `+12.0 V` into `R_load = 24 ohm` (`0.5 A`, `6.0 W`).
- **Power Stage**: High-side switch (`SW_HS_MOD`, driven by `PB1` / `do9` / `OC1A` at `62.5 kHz`), `L1 = 100 uH`, coupling capacitor `Cc = 22 uF`, freewheeling Schottky diode, `L2 = 100 uH`, `Cout = 100 uF`.
- **Feedback**: `30k / 10k` resistor divider (`Vout / 4` -> `3.00 V` at `12.0 V`) feeding `ADC0` (`channel=16` via `avr_adc_bridge`).
- **Controller**: Timer1 Fast PWM Mode 14 (`ICR1 = 255`, `62.5 kHz`) with fixed-point Q8 PI loop and conditional-integration anti-windup.

## Build & Simulate
```bash
make all
make sim
```
