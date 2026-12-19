#!/usr/bin/env bash
# Build the arm64 .deb for Cardputer Zero with the shared BSP sysroot.
set -euo pipefail
cd "$(dirname "$0")/.."
SDK="${CM0_SDK_ROOT:-$HOME/.local/share/cpz/sdk}"
mkdir -p .cache
[ -e .cache/sdk_bsp-src ] || ln -s "$SDK" .cache/sdk_bsp-src
cp "$HOME/.agents/cpz/toolchains/cp0-aarch64-linux-gnu.cmake" cmake/toolchains/cp0-aarch64-linux-gnu.cmake
cpz-cmake --preset cp0-cross
cpz-cmake --build --preset cp0-cross-rel -j"$(nproc)"
cpack --preset cp0-cross-deb
ls -la dist/*.deb
