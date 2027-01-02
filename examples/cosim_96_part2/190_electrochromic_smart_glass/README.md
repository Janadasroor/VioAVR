# Example 190: Electrochromic Smart-Tint Window Driver

VioAVR (`ATmega328P` @ 16 MHz) + VioMATRIXC co-simulation of a **bipolar electrochromic smart-glass H-bridge driver** transitioning between dark tint (`+1.50 V`) and clear bleach (`-1.00 V`) based on a sun glare sensor.

## Topology & Key Components

- **Electrochromic Glass Panel**: Reversible ion-intercalation capacitor `C_ec = 100 uF` with series ITO resistance `R_ser = 20 ohm` (`tau = 2.0 ms`) and `10k` leakage.
- **Bipolar H-Bridge Drive** (`±2.5 V` equivalent):
  - `TINT_DRV` (**PB1 / `OC1A` / `do9`**): positive tint polarity PWM (`62.5 kHz`)
  - `CLEAR_DRV` (**PB2 / `OC1B` / `do10`**): negative clear/bleach polarity PWM (`62.5 kHz`)
- **Dual-Channel `avr_adc_bridge` Feedback**:
  - Level-shifted panel voltage `2.5 V + 0.5 * V_ec` -> `ADC0` (`PC0`, `channel=16`, `chip=0`)
  - Sun glare sensor `v_glare` (`4.0 V` bright `0..10 ms` -> `1.0 V` overcast `10..22 ms`) -> `ADC1` (`PC1`, `channel=17`, `chip=0`)

## Firmware (`firmware.c`)

- **Timer1 Fast PWM Mode 14** (`ICR1 = 255`, prescaler `1`): `62.5 kHz` non-inverting PWM on both `OC1A` (`PB1`) and `OC1B` (`PB2`).
- **ADC0 / ADC1**: `500 kHz` ADC clock (prescaler `32`, `~26 us`/conversion).
- Selects `+1.50 V` (`ADC0 = 666`) when `v_glare > 2.5 V` and `-1.00 V` (`ADC0 = 410`) when overcast.
- Runs a signed fixed-point PI controller (`PI_SCALE = 16`, symmetric anti-windup `±255 * 16`) driving `OCR1A` for positive commands and `OCR1B` for negative commands.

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

## Verified Simulation Metrics (`.tran 5u 22m 0 10u uic`)

| Metric | Value |
| --- | --- |
| `vec_tint_avg` (`6m..9.5m`) | `+1.514 V` (target `+1.500 V`) |
| `vec_tint_pk` (`6m..9.5m`) | `+1.537 V` |
| `vec_clear_avg` (`17m..21.5m`) | `-0.976 V` (target `-1.000 V`) |
| `vec_clear_min` (`17m..21.5m`) | `-1.004 V` |
| `firmware.hex` size | `1380 bytes` |
| Exit status | `0` (`24,260` data rows) |
