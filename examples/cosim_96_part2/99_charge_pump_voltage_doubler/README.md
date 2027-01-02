# 99 — Closed-Loop Switched-Capacitor Charge-Pump Voltage Doubler (5 V to 8.5 V)

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** regulating a 5 V-to-8.5 V switched-capacitor Dickson charge-pump voltage doubler via pulse-skipping hysteretic burst control.

## Circuit Summary
- **Input Supply:** 5.0 V DC (`V_in`)
- **Pump Drive:** Timer1 Mode 14 Fast PWM on `PB1` (`OC1A` / `do9`), 50 kHz, 50% duty cycle, buffered through a 2 Ω driver resistance (`R_drv`)
- **Charge-Pump Stage:** `C_fly = 4.7 uF`, dual Schottky diodes (`D1`, `D2`, `is=1e-5 n=1.05 rs=0.05`), `C_out = 22 uF` (50 mΩ ESR)
- **Load:** `R_load = 400 Ω` (~21.25 mA at 8.5 V)
- **Feedback:** 20 kΩ / 10 kΩ divider (`Vfb = Vout / 3`, 2.833 V at 8.5 V) into `ADC0` (`PC0`, `channel=16` via `avr_adc_bridge`)

## Firmware Control
- 50 kHz square wave on `PB1` (`ICR1 = 319`, `OCR1A = 160`)
- ADC prescaler 32 (500 kHz ADC clock, AVcc = 5.0 V reference)
- Pulse-skipping hysteretic burst regulation around ADC count 580 (~8.50 V):
  - Disable `OC1A` (hold `PB1` low) when `ADC >= 579` (~8.48 V)
  - Re-enable 50 kHz burst when `ADC <= 577` (~8.45 V)

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 2u 8m 0 4u uic)
```

## Verified Results (4 ms – 8 ms Steady State)
- `vout_avg`: **8.5148 V**
- `vout_min`: **8.4242 V**
- `vout_max`: **8.6343 V**
- `vout_ripple`: **0.2101 V** (210.1 mVpp)
- `firmware.hex`: **729 bytes**
