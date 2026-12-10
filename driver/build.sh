#!/usr/bin/env bash
# Собирает driver_always_worn.so для linuxarm64 (Steam Frame).
# На x86_64 нужен aarch64-linux-gnu-g++, на arm64 хватит обычного g++.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

OPENVR_TAG="${OPENVR_TAG:-v2.5.1}"
if [ ! -f openvr/headers/openvr_driver.h ]; then
  git clone --depth 1 --branch "$OPENVR_TAG" https://github.com/ValveSoftware/openvr.git openvr
fi

if [ "$(uname -m)" = aarch64 ]; then CXX="${CXX:-g++}"; else CXX="${CXX:-aarch64-linux-gnu-g++}"; fi

out=always_worn/bin/linuxarm64
mkdir -p "$out"
"$CXX" -std=c++17 -O2 -fPIC -shared -fvisibility=hidden -Wall -Wextra \
  -static-libstdc++ -static-libgcc -Wl,--no-undefined -Wl,-z,defs \
  -isystem openvr/headers driver_always_worn.cpp -o "$out/driver_always_worn.so"
echo "OK: $out/driver_always_worn.so"
