#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${VIOAVR_BUILD_DIR:-${REPO_ROOT}/build}"
JOBS="${VIOAVR_JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)}"
SANITIZER_TMP_DIR=""

FAST_REGEX='^(vioavr_atdf_pack_audit|vioavr_peripheral_register_fuzzer_test|vioavr_cpu_jit_differential_fuzzer_test|vioavr_golden_firmware_e2e_test|vioavr_cross_peripheral_cosim_stress_test)$'
ASAN_TARGETS=(
    vioavr_peripheral_register_fuzzer_test
    vioavr_cpu_jit_differential_fuzzer_test
    vioavr_golden_firmware_e2e_test
    vioavr_cross_peripheral_cosim_stress_test
    vioavr_c_api_test
    vioavr_c_api_misuse_test
)
TSAN_TARGETS=(
    vioavr_gdb_stub_test
    vioavr_bridge_shm_test
    vioavr_cross_peripheral_cosim_stress_test
)

usage() {
    cat <<EOF
Usage: $(basename "$0") [--fast | --sanitizers | --help]

Modes:
  (default)       Configure (if needed), build build/, and run full CTest suite.
  --fast          Run fast reliability guardrails on existing build/ (ATDF audit,
                  peripheral fuzzer, JIT differential fuzzer, golden firmware E2E,
                  cross-peripheral cosim stress).
  --sanitizers    Run ASan+UBSan+LSan on core/new suites and TSan (under
                  setarch x86_64 -R when available) on concurrency suites in a
                  temporary directory cleaned up on exit.
  --help, -h      Show this help message.

Environment variables:
  VIOAVR_BUILD_DIR       Override default build directory (default: <repo>/build)
  VIOAVR_JOBS            Override parallel build/test jobs (default: nproc)
  VIOAVR_JIT_FUZZ_CASES  Cases per AVR architecture for JIT differential fuzzer
EOF
}

run_default() {
    if [[ ! -f "${BUILD_DIR}/build.ninja" ]]; then
        cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" -G Ninja \
            -DCMAKE_BUILD_TYPE=Release \
            -DVIOAVR_BUILD_TESTS=ON
    fi
    cmake --build "${BUILD_DIR}" -j "${JOBS}"
    ctest --test-dir "${BUILD_DIR}" --output-on-failure -j "${JOBS}"
}

run_fast() {
    if [[ ! -f "${BUILD_DIR}/build.ninja" ]]; then
        echo "Error: ${BUILD_DIR} is not configured. Run '$0' first." >&2
        exit 1
    fi
    echo "==> Running fast reliability guardrails (${BUILD_DIR})"
    ctest --test-dir "${BUILD_DIR}" --output-on-failure -j "${JOBS}" -R "${FAST_REGEX}"
}

cleanup_sanitizers() {
    if [[ -n "${SANITIZER_TMP_DIR}" ]]; then
        rm -rf "${SANITIZER_TMP_DIR}"
        SANITIZER_TMP_DIR=""
    fi
}

run_sanitizers() {
    SANITIZER_TMP_DIR="$(mktemp -d -t vioavr-sanitizers-XXXXXX)"
    trap cleanup_sanitizers EXIT INT TERM

    local asan_dir="${SANITIZER_TMP_DIR}/build-asan"
    local tsan_dir="${SANITIZER_TMP_DIR}/build-tsan"

    echo "==> Configuring ASan+UBSan+LSan in ${asan_dir}"
    cmake -S "${REPO_ROOT}" -B "${asan_dir}" -G Ninja \
        -DCMAKE_BUILD_TYPE=Debug \
        -DVIOAVR_BUILD_TESTS=ON \
        -DVIOAVR_ENABLE_SANITIZERS=ON \
        -DVIOAVR_USE_NATIVE_ARCH=OFF \
        -DVIOAVR_BUILD_COSIM=OFF

    echo "==> Building ASan+UBSan+LSan targets"
    cmake --build "${asan_dir}" -j "${JOBS}" --target "${ASAN_TARGETS[@]}"

    local asan_regex
    asan_regex="^($(IFS='|'; echo "${ASAN_TARGETS[*]}"))$"
    echo "==> Running ASan+UBSan+LSan tests"
    ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
    UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
    VIOAVR_JIT_FUZZ_CASES="${VIOAVR_JIT_FUZZ_CASES:-60}" \
        ctest --test-dir "${asan_dir}" --output-on-failure -j "${JOBS}" -R "${asan_regex}"

    echo "==> Configuring TSan in ${tsan_dir}"
    cmake -S "${REPO_ROOT}" -B "${tsan_dir}" -G Ninja \
        -DCMAKE_BUILD_TYPE=Debug \
        -DVIOAVR_BUILD_TESTS=ON \
        -DVIOAVR_ENABLE_SANITIZERS=OFF \
        -DVIOAVR_USE_NATIVE_ARCH=OFF \
        -DVIOAVR_BUILD_COSIM=OFF \
        -DCMAKE_C_FLAGS="-fsanitize=thread -fno-omit-frame-pointer" \
        -DCMAKE_CXX_FLAGS="-fsanitize=thread -fno-omit-frame-pointer" \
        -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=thread" \
        -DCMAKE_SHARED_LINKER_FLAGS="-fsanitize=thread"

    echo "==> Building TSan targets"
    cmake --build "${tsan_dir}" -j "${JOBS}" --target "${TSAN_TARGETS[@]}"

    local tsan_regex
    tsan_regex="^($(IFS='|'; echo "${TSAN_TARGETS[*]}"))$"
    echo "==> Running TSan tests"
    if command -v setarch >/dev/null 2>&1 && [[ "$(uname -m)" == "x86_64" ]]; then
        TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1 \
            setarch x86_64 -R ctest --test-dir "${tsan_dir}" --output-on-failure -j "${JOBS}" -R "${tsan_regex}"
    else
        echo "Warning: running TSan without 'setarch x86_64 -R' (may fail under ASLR on modern Linux kernels)" >&2
        TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1 \
            ctest --test-dir "${tsan_dir}" --output-on-failure -j "${JOBS}" -R "${tsan_regex}"
    fi
}

case "${1:-}" in
    "")
        run_default
        ;;
    --fast)
        run_fast
        ;;
    --sanitizers)
        run_sanitizers
        ;;
    --help|-h)
        usage
        ;;
    *)
        echo "Unknown option: $1" >&2
        usage >&2
        exit 2
        ;;
esac
