#!/usr/bin/env bash
# Build and run the laptop unit tests.
#   tests/run_tests.sh              build + run all tests
#   tests/run_tests.sh -R cmsis     run only tests whose name matches "cmsis"
#   tests/run_tests.sh --clean      delete the test build folder first
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build/host-tests"

if [[ "${1:-}" == "--clean" ]]; then
    rm -rf "$BUILD"
    shift
fi

# Use cmake from PATH, or the copy bundled with the STM32Cube VS Code extension.
CMAKE="$(command -v cmake || true)"
if [[ -z "$CMAKE" ]]; then
    for c in "$HOME/Library/Application Support/stm32cube/bundles/cmake/"*/CMake.app/Contents/bin/cmake \
             "$HOME/.local/share/stm32cube/bundles/cmake/"*/bin/cmake; do
        [[ -x "$c" ]] && CMAKE="$c"
    done
fi
if [[ -z "$CMAKE" ]]; then
    echo "cmake not found. Install it (e.g. 'brew install cmake') or the STM32Cube VS Code extension." >&2
    exit 1
fi
CTEST="$(dirname "$CMAKE")/ctest"

# Native compiler on purpose: these tests run on the laptop, not the STM32.
"$CMAKE" -S "$ROOT/tests" -B "$BUILD" -G "Unix Makefiles" -DCMAKE_C_COMPILER=cc >/dev/null
"$CMAKE" --build "$BUILD" -j 8
"$CTEST" --test-dir "$BUILD" --output-on-failure "$@"
