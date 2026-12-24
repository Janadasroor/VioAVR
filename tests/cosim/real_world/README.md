# Real-World Co-Simulation Tests (`VioAVR` + `VioMATRIXC`)

End-to-end mixed-signal test circuits pairing real ATmega328P firmware (compiled with `avr-gcc`) with real SPICE analog circuits via `VioMATRIXC`'s `d_cosim` engine and `libavr_cosim.so`:

1. **`pwm_rc_dac`** — Timer0 Fast PWM (62.5 kHz, `PD6`/`OC0A`) into a 1 kΩ / 100 nF RC low-pass DAC; verifies steady-state settling at 25% (~1.25 V) and 75% (~3.75 V) duty cycles (uses `step=1e-7`).
2. **`bjt_led_driver`** — `PB5` driving a `2N2222` NPN low-side switch, red LED diode model, and 220 Ω resistor on a 5 V rail; verifies `Vce_on < 0.30 V`, `Vce_off > 3.5 V`, and LED current ~12–16 mA.
3. **`button_debounce_led`** — `PD2` software debounce rejecting a 5 µs contact-bounce glitch and cleanly latching `PB5` on a real button press.
4. **`dual_mcu_mosfet`** — Two ATmega328P chips in one `d_cosim` instance (Master `PB5` → Slave `PD2` inverter → Slave `PB5` → 12 V N-channel MOSFET switching a 50 Ω load).

## Run

Requires `avr-gcc`, `avr-objcopy`, `gcc`, a built `libavr_cosim.so`, and an extracted `VioMATRIXC` (>= `v1.0.2`) release directory:

```bash
VMX_DIR=/path/to/viomatrixc-linux-x86_64 bash tests/cosim/real_world/run.sh
```

## Two-Stage SPWM Inverter Test (`run_spwm.sh`)

- **Stage 1 (`spwm_stage1_spice.cir`)** — Pure-SPICE 24 V bipolar SPWM H-bridge (20 kHz carrier, 500 Hz fundamental, `m_a=0.8`, dead-time hysteresis, freewheeling diodes, 440 µH / 4.7 µF LC filter, 10 Ω load, symmetric 100 kΩ common-mode bleed resistors).
- **Stage 2 (`spwm_mcu.c`)** — Replaces ideal gate sources with real ATmega328P Timer1 Mode 8 Phase-Correct PWM firmware (`PB1`/`OC1A` & `PB2`/`OC1B`, 1.25 µs hardware dead-time) driving the exact same power stage via `d_cosim`.

```bash
VMX_DIR=/path/to/viomatrixc-linux-x86_64 bash tests/cosim/real_world/run_spwm.sh
```

## Real-MOSFET SPWM H-Bridge Test (`run_spwm_mosfet.sh`)

Same two-stage verification using complementary power MOSFET models (`IRLZ44N`-class N-ch low-side, `IRF9540N`-class P-ch high-side) with gate capacitances (`Cgso`/`Cgdo`/`Cbd`), intrinsic body diodes, and `2N2222` NPN high-side level shifters (`-12 V` `Vgs` drive from `5 V` MCU logic on a `24 V` bus):

```bash
VMX_DIR=/path/to/viomatrixc-linux-x86_64 bash tests/cosim/real_world/run_spwm_mosfet.sh
```
