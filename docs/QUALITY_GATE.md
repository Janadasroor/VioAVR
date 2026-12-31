# VioAVR Quality Gate & Zero-Regression Playbook

This playbook documents the six permanent reliability guardrails established across the VioAVR reliability roadmap and the local/CI commands used to keep `main` regression-free.

## The 6 Reliability Guardrails

| Branch | Guardrail | CTest / Script Entry Point | Scope |
|---|---|---|---|
| **Branch 1** | Memory, UB & Race Hygiene | `asan-ubsan` / `tsan` presets; `vioavr_peripheral_register_fuzzer_test` | ASan+UBSan+LSan leak-free core & test suites (`258ea95`), TSan race fixes in `AvrCpu`/`GdbStub` and `Twi8x` UB fix (`8da17f6`), plus randomized peripheral register fuzzing. |
| **Branch 2** | ATDF Descriptor Integrity | `vioavr_atdf_pack_audit` (`tests/verify_atdf_packs.py`), `vioavr_pack_header_check` | Audits generated device headers against Microchip DFP ATDF packs to catch register address, bitmask, and vector mismatches (`f01e9ad`). |
| **Branch 3** | Interpreter vs. JIT Equivalence | `vioavr_cpu_jit_differential_fuzzer_test` | Differential equivalence fuzzer across `ATmega328P`, `ATmega2560` (22-bit PC), `ATtiny85`, and `ATtiny13` (8-bit SP) (`5bc3f05`). Tunable via `VIOAVR_JIT_FUZZ_CASES`. |
| **Branch 4** | Real Firmware E2E Parity | `vioavr_golden_firmware_e2e_test` | Compiles and executes real `avr-gcc` firmware end-to-end with Interpreter/JIT parity checks (`df562a0`). Requires `gcc-avr`, `avr-libc`, and `binutils-avr`. |
| **Branch 5** | Cross-Peripheral & Co-Sim Stress | `vioavr_cross_peripheral_cosim_stress_test` | Stress-tests coupled peripheral interactions (GPIO, pin mux, timers, co-sim bridge/viospice) and locks in the 5 Branch 5 core fixes (`9ffe736`). |
| **Branch 6** | Permanent Quality Gate | `CMakePresets.json`, `scripts/quality_gate.sh`, `.github/workflows/ci.yml` | Standardizes Ninja sanitizer presets, fast/full local gate scripts, CI LSan/TSan enforcement, and this playbook. |

## Local Commands

### CMake Presets

```bash
cmake --list-presets

# Default Release build + full CTest suite (build/)
cmake --preset default
cmake --build --preset default
ctest --preset default

# ASan + UBSan + LSan (build-asan/)
cmake --preset asan-ubsan
cmake --build --preset asan-ubsan
ctest --preset asan-ubsan

# ThreadSanitizer (build-tsan/)
cmake --preset tsan
cmake --build --preset tsan
setarch x86_64 -R ctest --preset tsan -R '^(vioavr_gdb_stub_test|vioavr_bridge_shm_test|vioavr_cross_peripheral_cosim_stress_test)$'
```

### Quality-Gate Script (`scripts/quality_gate.sh`)

```bash
# Default: configure (if needed), build build/, and run full CTest suite
./scripts/quality_gate.sh

# Fast gate: run the 5 targeted reliability guardrails against existing build/
./scripts/quality_gate.sh --fast

# Sanitizer gate: temporary ASan+UBSan+LSan + TSan run (auto-cleaned on exit)
./scripts/quality_gate.sh --sanitizers
```

### Deep JIT Differential Fuzzing

`vioavr_cpu_jit_differential_fuzzer_test` defaults to `200` cases per device (range `1..100000`). Override for deeper pre-merge sweeps on CPU/JIT changes:

```bash
VIOAVR_JIT_FUZZ_CASES=2000 ctest --test-dir build --output-on-failure -R '^vioavr_cpu_jit_differential_fuzzer_test$'
```

### Direct CTest Helpers

```bash
# List all registered tests
ctest --test-dir build -N

# Full suite with parallel execution
ctest --test-dir build --output-on-failure -j2

# Single reliability test with verbose output
ctest --test-dir build --output-on-failure -V -R '^vioavr_atdf_pack_audit$'
```

## Pre-Merge Checklist

### CPU / JIT Changes
- [ ] Run `./scripts/quality_gate.sh --fast`.
- [ ] Run a deeper JIT differential sweep: `VIOAVR_JIT_FUZZ_CASES=2000 ctest --test-dir build --output-on-failure -R '^vioavr_cpu_jit_differential_fuzzer_test$'`.
- [ ] Confirm `vioavr_golden_firmware_e2e_test` passes with real `avr-gcc` (not skipped).
- [ ] If touching execution loop, atomics, or stop/reset signaling, run the `tsan` preset under `setarch x86_64 -R`.

### Peripheral Changes
- [ ] Run `./scripts/quality_gate.sh --fast` (covers `vioavr_peripheral_register_fuzzer_test` and `vioavr_cross_peripheral_cosim_stress_test`).
- [ ] Run `asan-ubsan` on modified tests and fuzzers with `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1` and `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`.
- [ ] Add or update a targeted regression test covering the edge case or bug fix.

### ATDF / Device Descriptor Changes
- [ ] Run `ctest --test-dir build --output-on-failure -R '^(vioavr_pack_header_check|vioavr_atdf_pack_audit)$'`.
- [ ] Verify no unexpected diffs across unaffected MCU descriptors.
- [ ] Re-run `vioavr_golden_firmware_e2e_test` and `vioavr_cpu_jit_differential_fuzzer_test`.

### Co-Simulation / Bridge / Concurrency Changes
- [ ] Run `vioavr_cross_peripheral_cosim_stress_test` and `vioavr_cosim_pin_cap_test`.
- [ ] Run `vioavr_gdb_stub_test`, `vioavr_bridge_shm_test`, and `vioavr_cross_peripheral_cosim_stress_test` under the `tsan` preset (`setarch x86_64 -R`).
- [ ] Verify `asan-ubsan` passes with leak detection enabled (`detect_leaks=1`).
