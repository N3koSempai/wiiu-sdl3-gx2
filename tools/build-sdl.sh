#!/usr/bin/env bash
# Compila SDL3 (fork wut-port, con el backend SDL_gpu de GX2 incluido: src/gpu/gx2).
#   tools/build-sdl.sh            -> workspace/sdl_build/libSDL3.a  (+ instala en workspace/sdl_install)
#   SDL_SRC=<dir> SDL_BUILD=<dir> SDL_INSTALL=<dir> tools/build-sdl.sh   -> otro arbol de SDL (p. ej. una rama del driver) en otro directorio de build
set -euo pipefail
cd "$(dirname "$0")/.."
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"
SDL_SRC="${SDL_SRC:-external/SDL}"; SDL_BUILD="${SDL_BUILD:-workspace/sdl_build}"
tools/wiiu-cmake.sh -S "$SDL_SRC" -B "$SDL_BUILD" \
  -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/WiiU.cmake" -DCMAKE_BUILD_TYPE=Release \
  -DSDL_LIBICONV=OFF -DSDL_SYSTEM_ICONV=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_WIIU_TOOLS=OFF \
  -DSDL_RENDER_GPU="${SDL_RENDER_GPU:-OFF}" -DCMAKE_INSTALL_PREFIX="${SDL_INSTALL:-$PWD/workspace/sdl_install}" >/dev/null
cmake --build "$SDL_BUILD" -j"$(nproc)" 2>&1 | tail -2
cmake --install "$SDL_BUILD" >/dev/null
ls -l "$SDL_BUILD/libSDL3.a"
