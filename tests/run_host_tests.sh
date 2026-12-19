#!/usr/bin/env bash
# Build and run all host test suites (no LVGL): test_core, test_sysex, test_emulator_host.
# Reports PASS/FAIL per suite; exits non-zero if any suite fails.
set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 2

CXX="${CXX:-g++}"
CXXFLAGS=(-std=c++17 -I "$ROOT/src/core")
BUILD="${TMPDIR:-/tmp}/fm1zero-host-tests.$$"
mkdir -p "$BUILD" || exit 2
trap 'rm -rf "$BUILD"' EXIT

PKG="${FM1ZERO_TEST_PKG:-/tmp/zp12.fwsc}"
EMU="${FM1ZERO_TEST_EMU:-/tmp/fm1emu-x64/fm1-emu-0.6.0-linux-x86_64}"

failed=0
declare -a results=()

run_suite() {
    local name="$1"; shift
    echo "=== $name ==="
    if "$@"; then
        echo "-> PASS $name"
        results+=("PASS $name")
    else
        echo "-> FAIL $name"
        results+=("FAIL $name")
        failed=1
    fi
    echo
}

suite_core() {
    "$CXX" "${CXXFLAGS[@]}" \
        tests/test_core.cpp \
        src/core/fwsc.cpp src/core/json.cpp src/core/catalog.cpp src/core/sha256.cpp src/core/paths.cpp \
        -o "$BUILD/test_core" && "$BUILD/test_core"
}

suite_sysex() {
    "$CXX" "${CXXFLAGS[@]}" \
        tests/test_sysex.cpp \
        src/core/fm1_sysex.cpp src/core/fwsc.cpp src/core/sha256.cpp src/core/paths.cpp \
        -o "$BUILD/test_sysex" && \
        FM1ZERO_TEST_PKG="$PKG" "$BUILD/test_sysex"
}

suite_emulator() {
    "$CXX" "${CXXFLAGS[@]}" \
        tests/test_emulator_host.cpp \
        src/core/emulator.cpp src/core/fm1_sysex.cpp src/core/fwsc.cpp src/core/sha256.cpp src/core/paths.cpp \
        -o "$BUILD/test_emulator_host" && \
        FM1ZERO_TEST_PKG="$PKG" FM1ZERO_TEST_EMU="$EMU" timeout 180 "$BUILD/test_emulator_host"
}

run_suite test_core suite_core
run_suite test_sysex suite_sysex
run_suite test_emulator_host suite_emulator

echo "=== SUMMARY ==="
for r in "${results[@]}"; do echo "$r"; done
if [ "$failed" -ne 0 ]; then
    echo "HOST TESTS FAILED"
    exit 1
fi
echo "ALL HOST SUITES PASSED"
exit 0
