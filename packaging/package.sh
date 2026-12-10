#!/usr/bin/env bash
# Builds, tests and packages FrameAwake into dist/frameawake-aarch64.tar.gz.
#   TOOLCHAIN=cmake/aarch64-linux-gnu.cmake bash packaging/package.sh   (cross, x86 host)
#   bash packaging/package.sh                                           (native arm64)
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

BUILD=build
args=(-S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release)
[ -n "${TOOLCHAIN:-}" ] && args+=(-DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN")
cmake "${args[@]}"
cmake --build "$BUILD"
ctest --test-dir "$BUILD" --output-on-failure

rm -rf dist/frameawake && mkdir -p dist
cmake --install "$BUILD" --prefix dist/frameawake
tar -C dist -czf dist/frameawake-aarch64.tar.gz frameawake
echo "OK: dist/frameawake-aarch64.tar.gz"
