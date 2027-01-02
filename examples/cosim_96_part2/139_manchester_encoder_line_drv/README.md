# 139 — DC-Balanced Manchester Line Encoder & AC-Coupled Channel Decoder

VioAVR + VioMATRIXC mixed-signal co-simulation of an **ATmega328P @ 16 MHz** encoding a continuous `0xB3` bit stream in IEEE 802.3 Manchester code at `5 kbps` (`100 µs` half-bit) over an AC-coupled high-pass channel (`100 nF`, `10 kΩ` biased to `2.5 V`), with simultaneous Schmitt-trigger reception and mid-bit transition sync verification.

## Circuit Summary
- **Transmit:** `PB0` (`do8`, `MAN_TX`) -> `dac_bridge` (`0..5 V`)
- **AC-Coupled Channel:** `C_coup = 100 nF`, `R_bias = 10 kΩ` to `2.5 V` (`τ = 1.0 ms`, zero DC wander)
- **Schmitt Receiver:** `adc_bridge` (`in_low = 2.0 V`, `in_high = 3.0 V`) -> `PD2` (`di26`, `MAN_RX`)
- **Sync Output:** `PB1` (`do9`, `SYNC_OK`) asserted high after 6 consecutive verified mid-bit transitions

## Firmware Control
- Timer1 CTC mode (`WGM12`, prescaler 8, `OCR1A = 199`) generates exact `100 µs` half-bit ticks
- Encodes `0xB3` (`10110011`, MSB-first) per IEEE 802.3 (`1` = `0→1`, `0` = `1→0`)
- Samples `PD2` every half-bit and asserts `SYNC_OK` once mid-bit transitions lock

## Build & Run
```bash
make        # builds firmware.elf and firmware.hex with avr-gcc (-O2 -Wall -Wextra)
make sim    # runs ngspice -b circuit.cir (.tran 2u 6m 0 4u uic)
```

## Verified Results (2 ms – 6 ms Steady State)
- `line_avg`: **2.4982 V** (target `2.500 V`, zero DC wander)
- `line_min` / `line_max`: **−0.3113 V** / **5.2411 V**
- `line_vpp`: **5.5525 V**
- `t_sync_ok`: **1.4034 ms**
- `sync_avg` (`SYNC_OK`): **5.0000 V**
- `firmware.hex`: **852 bytes**
