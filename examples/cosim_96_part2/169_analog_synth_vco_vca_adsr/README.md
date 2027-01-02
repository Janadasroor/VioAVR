# Example 169: Analog Synthesizer ADSR Envelope Generator (VCO/VCA Voice)

VioAVR (`atmega328p` @ 16 MHz) + VioMATRIXC mixed-signal co-simulation of a **digital ADSR envelope generator** driving an analog behavioral **500 Hz VCO/VCA synthesizer voice**.

## Architecture

- **Gate Input:** `NOTE_GATE` pulse (`5 V` from `2 ms` to `12 ms`) driving `PD2` (`di26`).
- **Envelope Output:** `PB1` (`OC1A`/`do9`, Timer1 Fast PWM Mode 14, `ICR1 = 255` -> `62.5 kHz`), RC-filtered via `1 kΩ` / `150 nF` (`tau = 150 µs`) into `v_env`.
- **Status:** `PB0` (`do8`, `ENV_ACTIVE`) HIGH while envelope > 0.
- **VCO / VCA Voice:** `500 Hz` sine wave (`1.0 Vpk`) multiplied by normalized envelope `v_env / 5.0` to produce `v_audio`.

## Firmware (`firmware.c`)

Synchronized to the `16 µs` Timer1 overflow tick using Q8 fixed-point linear ramps:
- **Attack:** `2 ms` (`125` ticks, `0 -> 255`)
- **Decay:** `2 ms` (`125` ticks, `255 -> 153`, 60% Sustain)
- **Sustain:** `60%` (≈ `3.00 V`) held while `NOTE_GATE` is HIGH
- **Release:** `4 ms` (`250` ticks, `153 -> 0`)

## Build & Run

```bash
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs ngspice -b circuit.cir
```

## Verified Results

| Window | Metric | Value |
|---|---|---|
| `3.5 ms – 5.0 ms` (Attack peak) | `env_atk_peak` | `4.99526 V` (at `4.481 ms`) |
| `7.0 ms – 11.5 ms` (Sustain) | `env_sus_avg` / `audio_sus_rms` | `3.08231 V` / `0.435994 V` |
| `7.0 ms – 11.5 ms` (Sustain) | `act_sus` | `5.0 V` |
| `17.0 ms – 20.0 ms` (Post-Release) | `env_rel_avg` / `act_rel` | `8.72531e-08 V` / `0.0 V` |

`ngspice` exit code: `0` (`15083` rows).
