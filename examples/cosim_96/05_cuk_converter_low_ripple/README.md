# 05: 12V → -5V Low-Ripple Ćuk Converter with Digital PI Control

Real-world VioAVR + VioMATRIXC co-simulation example featuring an ATmega328P (@ 16 MHz) regulating an inverting Ćuk DC-DC converter from **12 V** to **-5.0 V** (10 Ω load, 0.5 A).

## Architecture
- **MCU (`firmware.c`)**:
  - Timer1 Fast PWM (mode 14, `ICR1 = 319`) on **PB1 (OC1A)** at **50 kHz**
  - **ADC0 (PC0)** reads inverted sense voltage `Vfb = -Vout / 2.0` (`-5.0 V → +2.5 V`, target code `512`)
  - Soft-start reference ramp + fixed-point PI controller with anti-windup and duty clamp (`5%–56.25%`)
- **Power Stage (`circuit.cir`)**:
  - `L1 = 150 µH`, low-side `SW_MOS`, `C_t = 22 µF`, freewheeling Schottky diode `D_fw` to GND
  - `L2 = 150 µH`, `C_out = 100 µF` (50 mΩ ESR), `R_load = 10 Ω`
  - Behavioral sense amp `B_sense`: `V = min(4.95, max(0, -V(vneg)/2.0))`

## Build & Run
```bash
make all
make sim
```
