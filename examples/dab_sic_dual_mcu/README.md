# DAB + SiC SPWM Inverter Dual-`ATmega328P` (12-Gate, 3-PID)

End-to-end mixed-signal co-simulation showcase coupling **two live `ATmega328P @ 16 MHz` microcontrollers** inside **VioAVR** with a **VioMATRIXC** (`d_cosim` / XSPICE) SPICE power stage — **no behavioral SPWM sources**. All 12 MOSFET gates are driven directly from simulated MCU pins.

## Architecture

- **Microcontrollers (dual `ATmega328P @ 16 MHz`, `d_cosim`):**
  - **Chip 0 (`mcu_dab`, `firmware/dab_fw.c` — `876 B` flash):** Loops 1 & 2 (DC-link voltage & current PI controllers) driving 8 DAB gate channels (`l0`–`l7`).
  - **Chip 1 (`mcu_inv`, `firmware/inv_fw.c` — `2,156 B` flash):** Loop 3 (AC RMS voltage PI → modulation index `m`) + 20 kHz Timer1 SPWM driving 4 inverter gate channels (`l_ia`–`l_id`).
    - Dual-anchor timing: `t_frame += FRAME_TICKS` (`FRAME_TICKS = 902u`) for locked 50.00 Hz output + `t_edge = TCNT1` for symmetric pulse crests.
    - Slack-scheduled ADC/LUT/PI execution runs mid-pulse only when `|da - db| > 160u` ticks (and not at zero-crossing indices), deferring cleanly after PWM ends otherwise.
- **Power Stage (12 datasheet-extracted `VDMOS` MOSFETs):**
  - **DAB Primary (60 V bus):** 4× Infineon `IPT015N10N5` (100 V, 1.5 mΩ OptiMOS 5).
  - **DAB Secondary & Inverter (400 V bus):** 8× Wolfspeed `C3M0065090D` (900 V, 65 mΩ SiC MOSFET).
- **Gate Drive & Protection:**
  - Bipolar asymmetric turn-on/turn-off gate resistance (`Rg_on = 4.7 Ω` / `Rg_off = 1.5 Ω` OptiMOS 5; `Rg_on = 10.0 Ω` / `Rg_off = 2.2 Ω` SiC).
  - Active Miller clamp (`SW_MC`) on the 900 V SiC devices (`C3M0065090D_ASYM`).
  - `UCC21520`-style secondary hardware interlock preventing simultaneous high-side/low-side conduction.

## Directory Layout

```
examples/dab_sic_dual_mcu/
├── firmware/
│   ├── Makefile                    # Builds dab_fw.{elf,hex} & inv_fw.{elf,hex}
│   ├── dab_fw.c                    # Chip 0: DAB 8-gate controller (876 B flash)
│   ├── inv_fw.c                    # Chip 1: Inverter 4-gate SPWM + RMS PI (2,156 B flash)
│   └── gen_inv_fw.py               # Sine LUT / firmware generator helper
├── netlists/
│   ├── dab_full_ac_viomatrixc.cir  # Phase 1 ideal open-loop baseline
│   ├── dab_fixed_p1.cir            # DAB stage with OptiMOS 5 / SiC & Miller clamp
│   ├── dab_fixed_inv.cir           # SiC SPWM inverter stage
│   ├── dab_all12gates_3pid.cir     # Full 12-gate, 3-PID dual-MCU closed-loop netlist
│   ├── dab_all12gates_3pid_100ns.cir # Precision 100 ns step netlist (portable paths)
│   └── spiceinit.example           # Example .spiceinit pointing to viospice.cm
├── scripts/
│   ├── run_all12gates_3pid.py
│   ├── run_all12gates_3pid_100ns.py
│   ├── run_shoot_through.py
│   ├── run_fixed_sic.py
│   ├── plot_purity_thd.py
│   └── plot_plecs_visual_match_100ns_clean.py
└── plots/
    ├── dab_plecs_visual_match_100ns_clean.png
    ├── dab_shoot_through_fixed.png
    ├── dab_rms_voltage.png
    ├── dab_all12gates_3pid_e2e.png
    └── dab_phase1_vs_plecs.png
```

## Verified Results (`0–20.00 ms`, `step = 100 ns`)

| Metric | VioAVR + VioMATRIXC | PLECS Reference |
| --- | ---: | ---: |
| AC Output THD | `0.74%` | `0.48%` |
| 3rd Harmonic (`H3`) | `0.47%` | — |
| Aligned Waveform RMSE | `3.06 V` | — |
| Fundamental Frequency (`f0`) | `49.97 Hz` | `50.00 Hz` |
| AC Output RMS Voltage | `228.00 Vrms` | — |
| DC-Link Voltage / Ripple | `400.22 V` / `6.93 Vpp` | — |
| True Channel Overlap (sampled legs) | `0.0 ns` | — |

### Key Plots

- `plots/dab_plecs_visual_match_100ns_clean.png` — 100 ns clean visual overlay vs. PLECS reference.
- `plots/dab_all12gates_3pid_e2e.png` — Full 12-gate, 3-PID end-to-end closed-loop transient waveforms.
- `plots/dab_rms_voltage.png` — RMS voltage tracking plot alongside power stage waveforms.
- `plots/dab_shoot_through_fixed.png` — Gate-to-source verification showing `0.0 ns` true channel overlap after dead-time & Miller clamp fixes.
- `plots/dab_phase1_vs_plecs.png` — Phase 1 baseline validation against PLECS.

## `VioMATRIXC` Dependency & Build Notes

- **Repository:** `https://github.com/Janadasroor/VioMATRIXC.git`
- **Verified Commit:** `ca77e5cc` (`fix(parser): preserve case for all balanced quoted strings in XSPICE/CIDER .model lines`, directly after `f4c86a3` `fix(cosim): include stdbool.h in sharedspice.h and clean up d_cosim path/delay handling`).
- **Why this fork commit matters:**
  - Upstream/older ngspice parsers could lowercase quoted file paths inside `d_cosim` `.model` lines (`simulation="..."` / `sim_args=[...]`); `ca77e5cc` preserves case across all balanced quoted strings.
  - `f4c86a3` fixes missing `<stdbool.h>` in `sharedspice.h` and `d_cosim` path/delay handling.
  - Note: configure with `--enable-vicompat` when LTspice compatibility mode (`vicompat=lt`) is desired in `spinit`.

## Step-by-Step Build & Run

### 1. Build `VioMATRIXC`

```bash
git clone https://github.com/Janadasroor/VioMATRIXC.git /tmp/viomatrixc
cd /tmp/viomatrixc
git checkout ca77e5c
./compile_linux.sh   # or ./configure --enable-xspice --enable-klu --enable-openmp --enable-vicompat --prefix=/tmp/viomatrixc_install && make -j$(nproc) && make install
```

### 2. Build `libavr_cosim.so` and `viospice.cm` (VioAVR)

```bash
cmake -S /tmp/VioAVR -B /tmp/dab_challenge/build_cosim -G Ninja \
  -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/dab_challenge/build_cosim -j$(nproc) --target avr_cosim viospice
```

*(Note: `VIOAVR_BUILD_APPS` is unused by the current CMakeLists and can be omitted.)*

### 3. Build Firmware (`avr-gcc`)

```bash
cd /tmp/VioAVR/examples/dab_sic_dual_mcu/firmware
make
# Produces dab_fw.hex (876 B flash) and inv_fw.hex (2,156 B flash)
```

### 4. Configure `.spiceinit` & Run the 100 ns Netlist

```bash
cd /tmp/VioAVR/examples/dab_sic_dual_mcu/netlists
cp spiceinit.example .spiceinit
# Edit .spiceinit so `codemodel` points to your built viospice.cm,
# and update `simulation="..."` in dab_all12gates_3pid_100ns.cir if libavr_cosim.so is elsewhere.

/tmp/viomatrixc_install/bin/ngspice -b dab_all12gates_3pid_100ns.cir
```

To inspect THD/harmonics or regenerate plots from the resulting `.dat` file, run the scripts under `scripts/` (for example, `python3 scripts/plot_purity_thd.py` or `python3 scripts/plot_plecs_visual_match_100ns_clean.py`). Raw `.dat` waveforms are intentionally excluded from Git to keep the repository lightweight.
