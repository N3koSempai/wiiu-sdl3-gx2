#!/usr/bin/env bash
# Copyright (c) 2026 n3kosempai
# SPDX-License-Identifier: Zlib
#
# Builds computec (the compute shader compiler) against the libcafeglsl.a made by tools/build-cafeglsl-wiiu.sh.
# Result: workspace/wiiu-computec/computec
set -euo pipefail
cd "$(dirname "$0")/../.."
CAFE="${CAFEGLSL_DIR:-$PWD/workspace/cafeglsl-wiiu}/repo"
LIB="$CAFE/build-host/cafecompiler/libcafeglsl.a"
[ -f "$LIB" ] || { echo "missing $LIB: run tools/build-cafeglsl-wiiu.sh first" >&2; exit 1; }
mkdir -p workspace/wiiu-computec
g++ -std=c++17 -O2 -Wall -Wl,--gc-sections -I"$CAFE/cafecompiler" tools/wiiu-computec/computec.cpp "$LIB" -lz -lpthread -lm -ldl -o workspace/wiiu-computec/computec
echo "built workspace/wiiu-computec/computec"
