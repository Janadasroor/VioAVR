# VioAVR Co-Simulation Contract

This document defines the technical contract between the VioAVR Instruction Set Simulator (ISS) and external simulators (primarily VioMATRIXC / ngspice and Qt-based UI).

## 1. Timing and Synchronization

### 1.1 Cycle-to-Time Mapping
- The simulation assumes a fixed AVR clock frequency (default: 16 MHz, overridable via `freq=<Hz>` in `d_cosim` `sim_args`).
- One AVR cycle corresponds to exactly `1.0 / Frequency` seconds (e.g., 62.5 ns @ 16 MHz).
- The `SyncEngine` is responsible for yielding execution to the host at specific synchronization points.

### 1.2 Synchronization Ownership (The "Master" Loop)
- **VioMATRIXC / ngspice as Master (`d_cosim`):** Active mode for SPICE co-simulation. VioMATRIXC's `d_cosim` code model dynamically loads `libavr_cosim` (Apache 2.0 / GPLv3 plugin boundary) and calls `Cosim_setup()`, `step()`, `in_fn()`, and `cleanup()` on the shim. On each step, `avr_cosim_shim.cpp` accumulates `info->vtime` deltas and advances each embedded AVR instance in `1 µs` minimum quanta via `vioavr_step_duration()`. JIT defaults to **off** in `d_cosim` so `run()` strictly honors the cycle budget.
- **VioAVR as Master (`SyncEngine`):** Used by standalone / host-driven integrations where the ISS runs on its own thread and pauses at `ISyncPolicy` synchronization points.

### 1.3 Quantum and Drift
- A "Quantum" is the maximum number of AVR cycles the ISS is allowed to run before forced synchronization.
- **Drift**: Pin changes occurring *within* a quantum are timestamped with the exact cycle count. The analog simulator must decide whether to rewind or interpolate these events.
- **VioAVR Guarantee**: All `PinStateChange` events are emitted with precise cycle timestamps relative to the start of the simulation.

## 2. Pin State and Analog Mapping

### 2.1 Digital-to-Analog (Output)
- AVR Digital Low (0) -> Mapping defined by bridge (e.g., 0V).
- AVR Digital High (1) -> Mapping defined by bridge (e.g., 5V or 3.3V).
- Output pins (`DDR=1`) drive `{ZERO/ONE, STRONG}` (or open-drain `{ZERO, STRONG/HI_IMPEDANCE}` when `wired_and` is set). Input pins (`DDR=0`) release to `HI_IMPEDANCE` so external pull-ups and drivers determine the bus voltage.

### 2.2 Analog-to-Digital (Input)
- **Thresholding**: VioAVR peripherals (GPIO, INT, Timer) use a normalized threshold model (0.0 to 1.0).
- **Hysteresis**: (Planned) Implement a Schmitt-trigger model in the `AnalogSignalBank` to prevent rapid oscillations at the threshold.
- **Sampling**: Input signals are sampled at the start of each AVR cycle.

## 3. Threading, Memory Safety, and ABI Contract

### 3.1 Pin Update Strategy
- **Outputs**: `PinStateChange` events are buffered in the `SyncEngine` and consumed by the bridge. This is a single-producer (ISS), single-consumer (Bridge) relationship.
- **Inputs**: External writes to `AnalogSignalBank` must be thread-safe. A `std::atomic` or `std::mutex` will protect the shared voltage levels.

### 3.2 Command/Control Path
- The `SyncEngine::resume()` and `SyncEngine::wait_until_resumed()` provide the primary handshake for pausing the ISS for debugging or analog convergence.

### 3.3 `d_cosim` ABI and Plugin Boundary
- **License boundary:** `VioMATRIXC` (Apache 2.0) stays independent of `VioAVR` (GPLv3). `libavr_cosim` compiles against only the self-contained public headers `ngspice/cosim.h`, `ngspice/cmtypes.h`, and `ngspice/miftypes.h` (no `ngspice/config.h` or configured `VioMATRIXC` build tree required).
- **Build-time paths:** `cosim/CMakeLists.txt` accepts `VioMATRIXC_INCLUDE_DIR` (for `avr_cosim`) and optionally `VioMATRIXC_BUILD_INCLUDE` (for `ngspice/config.h`, required only to build `viospice.cm`). `viospice.cm` is compiled once and copied to `cosim/avr_adc_bridge.cm` as a backwards-compatible alias.
- **ABI verification:** Shared constants live in `cosim/avr_cosim_abi.h`:
  - `vioavr_cosim_abi_tag()` returns `"viospice-cm-abi-v1"`, matching `VioMATRIXC`'s `vio_cosim_abi_tag()`.
  - `vioavr_cosim_bridge_abi_version()` returns `1`.
  - Analog bridges in `viospice.cm` verify both symbols before invoking `vioavr_*` functions and refuse mismatched pairs.


### 3.4 Per-Chip Pin Vector Mapping (`d_cosim`)
- **Backward compatibility (classic MCUs):** Devices whose ports are a subset of `PORTA..PORTD` (e.g., `ATmega328P`) retain the fixed 32-pin layout per chip (`PORTA=0–7`, `PORTB=8–15`, `PORTC=16–23`, `PORTD=24–31`), so `N=1` exposes 32 pins and `N=2` exposes 64 pins.
- **High-pin-count MCUs (e.g., `ATxmega128A1U`):** Devices with any port beyond `PORTD` are mapped sequentially in `DeviceCatalog` port order (up to 16 ports / 128 pins per chip). For `ATxmega128A1U`, all 11 ports (`PORTA`, `PORTB`, `PORTC`, `PORTD`, `PORTE`, `PORTF`, `PORTH`, `PORTJ`, `PORTK`, `PORTQ`, `PORTR`) are exposed as 88 pins (`0–87`).
- **Override:** `sim_args` accepts an optional `pins=<N>` flag (clamped to `[32, 128]` and rounded up to a multiple of 8).
- **Multi-chip layout:** Each chip receives a cumulative `pin_base`, and the `d_cosim` instance exposes `in_count = out_count = sum(chip.pin_count)`.

## 4. Multi-MCU Analog Bridge Registry
- `avr_cosim_shim.cpp` registers every instantiated AVR chip handle (across both multi-chip single `d_cosim` devices and multiple `d_cosim` devices) in a process-global slot table (up to 64 chips).
- Exported lookup functions:
  - `vioavr_cosim_get_chip_count()`
  - `vioavr_cosim_get_chip_handle(int chip_index)`
  - `vioavr_cosim_get_active_handle()` (backwards-compatible alias for the first active chip)
- All three analog bridge models (`avr_adc_bridge`, `avr_dac_bridge`, `avr_vcc_bridge`) accept an optional `chip` model parameter (default `0`):
  ```spice
  .model adc_mcu1 avr_adc_bridge(channel=0 chip=1)
  .model dac_mcu1 avr_dac_bridge(channel=0 chip=1)
  .model vcc_mcu1 avr_vcc_bridge(chip=1)
  ```
- On POSIX, bridges resolve shim symbols via `dlsym(RTLD_DEFAULT, ...)`. On Windows, bridges resolve them via `GetModuleHandleA`/`GetProcAddress` (with `EnumProcessModules` fallback).
