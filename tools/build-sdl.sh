#!/usr/bin/env bash
# Compila SDL3 (fork wut-port, con el backend SDL_gpu de GX2 incluido: src/gpu/gx2).
#   tools/build-sdl.sh            -> workspace/sdl_build/libSDL3.a  (+ instala en workspace/sdl_install)
set -euo pipefail
cd "$(dirname "$0")/.."
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"
tools/wiiu-cmake.sh -S external/SDL -B workspace/sdl_build \
  -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/WiiU.cmake" -DCMAKE_BUILD_TYPE=Release \
  -DSDL_LIBICONV=OFF -DSDL_SYSTEM_ICONV=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_WIIU_TOOLS=OFF \
  -DSDL_RENDER_GPU=OFF -DCMAKE_INSTALL_PREFIX="$PWD/workspace/sdl_install" >/dev/null
cmake --build workspace/sdl_build -j"$(nproc)" 2>&1 | tail -2
cmake --install workspace/sdl_build >/dev/null
ls -l workspace/sdl_build/libSDL3.a
