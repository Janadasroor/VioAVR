# Example 137: RS-485 Half-Duplex Differential Bus Transceiver

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of an **RS-485 half-duplex differential bus transceiver** with `DE` direction enable, `120 Ω` line termination, twisted-pair RC line modeling, fail-safe bias resistors, and differential receiver loopback verification.

## Architecture

- **MCU Signals:**
  - `PB0` (`do8`): `DE` (Driver Enable, active HIGH)
  - `PB1` (`do9`): `TXD` (10 kbps bit-banged UART, idle HIGH)
  - `PB2` (`do10`): `TX_DONE` (asserted HIGH after frame completion, `DE` release, and idle bias verification)
  - `PD2` (`di26`): `RX_OUT` (differential receiver output, HIGH when `V(bus_a) - V(bus_b) > 0.1 V`)
- **Differential Line & Biasing:**
  - Tri-stated complementary RS-485 driver (`1.0 V` / `4.0 V`, `10 Ω` on-resistance)
  - 2-segment symmetric twisted-pair RC line (`2 Ω` / `500 pF` per leg per segment)
  - `120 Ω` termination resistor across `bus_a` and `bus_b`
  - Fail-safe bias network (`560 Ω` pull-up to `5 V` on `bus_a`, `560 Ω` pull-down to `0 V` on `bus_b` -> `+0.484 V` idle differential voltage)

## Firmware (`firmware.c`)

1. Waits `300 µs` in idle receive mode (`DE = 0`, `TXD = 1`).
2. Asserts `DE = 1` and transmits two back-to-back `0xA5` UART frames (10 kbps, `100 µs`/bit, 8N1).
3. Releases `DE = 0`, waits `200 µs` for the bus to settle to fail-safe idle bias, checks `RX_OUT` HIGH on `PD2`, and asserts `TX_DONE` on `PB2`.

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results

| Window | Metric | Value |
|---|---|---|
| `0.3 ms – 2.5 ms` (active TX) | `V(bus_a) - V(bus_b)` swing | `-2.28841 V .. +2.48677 V` |
| `3.0 ms – 4.0 ms` (idle fail-safe) | `vdiff_idle` | `+0.484007 V` |
| `3.0 ms – 4.0 ms` (idle fail-safe) | `de_idle` / `rx_idle` / `tx_done` | `0.0 V` / `5.0 V` / `5.0 V` |

`ngspice` exit code: `0` (`1620` rows).
