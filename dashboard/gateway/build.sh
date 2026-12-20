#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
INCLUDE_DIR="${REPO_ROOT}/include"

CXX="${CXX:-g++}"
CXXFLAGS=(-std=c++20 -O2 -Wall -Wextra -I"${INCLUDE_DIR}")
LDFLAGS=(-lrt)

echo "Building shm_bridge and shm_reader..."
"${CXX}" "${CXXFLAGS[@]}" "${SCRIPT_DIR}/shm_bridge.cpp" -o "${SCRIPT_DIR}/shm_bridge" "${LDFLAGS[@]}"
"${CXX}" "${CXXFLAGS[@]}" "${SCRIPT_DIR}/shm_reader.cpp" -o "${SCRIPT_DIR}/shm_reader" "${LDFLAGS[@]}"
echo "Done."
